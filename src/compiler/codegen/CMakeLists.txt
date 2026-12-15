# SPDX-License-Identifier: MIT

# First C++ codegen slice (docs/design/codegen.md): IR -> native C++ source text. Codegen reads the
# IR only (AGENTS.md non-negotiable 4), so it links tessera_ir and nothing else from the project.
add_library(tessera_codegen STATIC
    src/binding_reads.cpp
    src/binding_reads_expr.cpp
    src/binding_reads_list.cpp
    src/codegen.cpp
    src/emit_base.cpp
    src/emit_base_accessors.cpp
    src/emit_locator_ids.cpp
    src/scaffold.cpp
    src/emit_component.cpp
    src/emit_handler_body.cpp
    src/emit_collect_instances.cpp
    src/emit_composition.cpp
    src/emit_slots.cpp
    src/emit_multi_root.cpp
    src/emit_lazy_branches.cpp
    src/emit_composition_graph.cpp
    src/emit_conditional.cpp
    src/emit_controlled.cpp
    src/emit_dirty.cpp
    src/emit_dynamic_header.cpp
    src/emit_dynamic_plan.cpp
    src/emit_dynamic_plan_template.cpp
    src/emit_dynamic_plan_query.cpp
    src/emit_dynamic_plan_util.cpp
    src/emit_events.cpp
    src/emit_event_adapters.cpp
    src/emit_handler_captures.cpp
    src/emit_call_prop.cpp
    # emit_expr.cpp is the expression switch; naming/literal spelling and the action emitter are
    # separate TUs (issue #327: the file was 578 lines, over the 500 hard limit).
    src/emit_expr.cpp
    src/emit_initializer.cpp
    src/emit_expr_operand.cpp
    src/emit_mixed_concat.cpp
    src/emit_expr_tail.cpp
    src/emit_expr_actions.cpp
    src/emit_control.cpp
    src/emit_list_concat.cpp
    # Issue #1625: `list.sort(...)`, split from emit_expr.cpp at the 500-line hard limit.
    src/emit_list_sort.cpp
    src/emit_map_ops.cpp
    src/emit_message.cpp
    src/emit_expr_names.cpp
    # ADR-066 item 3: whether a component needs the list/string helpers (issue #653).
    src/emit_list_ops.cpp
    src/emit_form_buttons.cpp
    src/emit_form_submit.cpp
    src/emit_form_rules.cpp
    src/form_binding_rules.cpp
    src/emit_form_state.cpp
    src/emit_forms.cpp
    # `environment` hook values (docs/specs/jsx-subset-v1.md section 7.1, issue #692): the fields,
    # the host-facing setters and the accessors for `useBreakpoint`/`useTheme`.
    src/emit_environment.cpp
    src/emit_layout_observe.cpp
    src/emit_schedule.cpp
    src/emit_observables.cpp
    src/emit_storage.cpp
    src/emit_overlay.cpp
    src/emit_stage.cpp
    src/emit_flow_figure.cpp
    src/emit_flow_figure_emit.cpp
    src/emit_services.cpp
    src/emit_timers.cpp
    src/emit_mutations.cpp
    src/emit_async_effects.cpp
    src/emit_async_join.cpp
    src/emit_payload_locals.cpp
    src/emit_store.cpp
    src/emit_behavior_callbacks.cpp
    src/emit_behavior_options.cpp
    src/emit_behavior_outputs.cpp
    src/emit_behaviors.cpp
    src/emit_snapshot.cpp
    src/emit_resources.cpp
    src/emit_suspense.cpp
    src/emit_stylesheet_embed.cpp
    src/emit_static_names.cpp
    src/emit_theme_embed.cpp
    src/emit_record_hash.cpp
    src/emit_types_header.cpp
    src/emit_vector.cpp
    src/emit_canvas.cpp
    src/emit_vector_stroke.cpp
    src/emit_image.cpp
    src/emit_image_remote.cpp
    # Image load outcome (#1358, ADR-098): tracker declarations and the flush-time dispatcher.
    src/emit_image_load.cpp
    src/form_binding.cpp
    src/emit_header.cpp
    src/emit_focus.cpp
    src/emit_item_captures.cpp
    src/emit_item_props.cpp
    src/emit_lifecycle.cpp
    src/emit_item_instances.cpp
    src/emit_list.cpp
    # The per-item content pass (issue #1240), split from emit_list.cpp when that file reached the
    # line budget.
    src/emit_item_content.cpp
    # Retained per-item slot lists (issue #1191), split from emit_list.cpp likewise.
    src/emit_slot_list.cpp
    # The `#line` map of issue #78: markers the ADR-040 reshaping writes become directives before
    # the file is returned. Off by default, so the committed goldens stay byte-identical.
    src/emit_line_map.cpp
    src/emit_node.cpp
    src/emit_node_attributes.cpp
    src/emit_node_behavior.cpp
    src/emit_node_support.cpp
    src/emit_prop_values.cpp
    src/emit_props.cpp
    src/emit_record_props.cpp
    src/emit_provider_push.cpp
    src/emit_forwarded_context.cpp
    src/emit_virtual.cpp
    src/emit_virtual_geometry.cpp
    src/emit_virtual_scroll.cpp
    src/emit_window.cpp
    src/interpolation.cpp
    src/interpolation_format.cpp
    src/value_ops.cpp
    src/value_expr_type.cpp
    src/text_type_declared.cpp)

target_include_directories(tessera_codegen
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src)

target_link_libraries(tessera_codegen PUBLIC tessera_ir)
target_compile_features(tessera_codegen PUBLIC cxx_std_23)

# Layering rule: codegen sees the IR and its own headers, never the parser, lowering or the UI.
get_target_property(_tessera_codegen_links tessera_codegen LINK_LIBRARIES)
if (NOT _tessera_codegen_links STREQUAL "tessera_ir")
    message(FATAL_ERROR "tessera_codegen must link exactly tessera_ir, found: ${_tessera_codegen_links}")
endif ()

# The CLI driver is the only place that reads JSX and calls the front end; it is a separate target
# so the tessera_codegen library keeps its IR-only dependency (docs/guides/developer-workflow.md).
add_executable(tessera_codegen_cli
    ${PROJECT_SOURCE_DIR}/tools/codegen/main.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_inputs.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_source_file.cpp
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

target_include_directories(tessera_codegen_cli PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
target_link_libraries(tessera_codegen_cli PRIVATE
    tessera_codegen
    tessera_harness
    tessera_services_manifest
    tessera_ir_ids
    tessera_lowering
    # A `*.module.css` is scoped before it is embedded (issue #463).
    tessera_css_module
    # The CLI compiles CSS into the blobs codegen embeds (issue #81, ADR-048); the library does not.
    tessera_style
    # The project image bundle probes PNG/JPEG/WebP headers for the limit check (#1299).
    tessera_image)
set_target_properties(tessera_codegen_cli PROPERTIES OUTPUT_NAME tessera_codegen)

# The Emscripten build of the CLI is a Node tool, never a browser/sample-app artifact (issue #164,
# docs/design/compiler-wasm.md): the design-time preview compiles .tsx with the same front end the
# native CLI uses, so the two must behave identically.
#
#   -sENVIRONMENT=node  emits a Node loader only; there is no DOM/browser shim to link against.
#   -sNODERAWFS=1       routes <cstdio>/<filesystem> to Node's synchronous `fs` calls instead of
#                       Emscripten's in-memory MEMFS. Without it the CLI cannot open the .tsx input
#                       or write the output at all (MEMFS only holds what was preloaded), which made
#                       the Wasm compiler unusable outside a preload-manifest build.
#
# NODERAWFS must never leak into a browser artifact: it is undefined in a browser because browsers
# have no synchronous host filesystem, and it would defeat the point of a self-contained preview
# module. Both flags therefore live on this one target, not in a global link option.
if (EMSCRIPTEN)
    # -sSTACK_SIZE: the default 64 KB stack overflows in the recursive record emission and lowering
    #   of a wide project (the gallery), which surfaced as "memory access out of bounds".
    # -sALLOW_MEMORY_GROWTH / -sMAXIMUM_MEMORY: a whole project is parsed and lowered in one run, so
    #   the heap grows past the initial 16 MB instead of aborting (OOM).
    target_link_options(tessera_codegen_cli PRIVATE -sNODERAWFS=1 -sENVIRONMENT=node
        -sSTACK_SIZE=5MB -sALLOW_MEMORY_GROWTH=1 -sMAXIMUM_MEMORY=4GB)
endif ()

# The browser diagnostics module (issue #165, P1 of docs/design/reference-equantic-ui.md section 7.4):
# the same front end, analysis, lowering, validator and diagnostics serializer the CLI uses, behind one
# C export the preview page calls with the textarea contents in memory.
#
# Host builds compile the same sources as an OBJECT library instead of the module. It has no `main`, so
# it cannot be an executable there, but compiling it natively is what keeps the entry point
# type-checked on the ordinary Windows/Linux lanes: the Wasm lane builds once per push, the host lanes
# run constantly. The sources are listed once below and shared by both branches.
set(_tessera_diagnostics_sources
    ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_entry.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/diagnose.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/diagnostics_json.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/diagnostic_record.cpp
    # The project staging every preview module shares (`wasm_project_stage.hpp`): the page hands the
    # module its files one at a time through these four exports.
    ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_project_stage.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_project_exports.cpp)

if (NOT EMSCRIPTEN)
    add_library(tessera_diagnostics_entry OBJECT ${_tessera_diagnostics_sources})
    target_link_libraries(tessera_diagnostics_entry PRIVATE tessera_message_format tessera_harness)
    target_include_directories(tessera_diagnostics_entry
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_link_libraries(tessera_diagnostics_entry PRIVATE
        tessera_codegen
        tessera_ir_ids
        tessera_lowering)
else ()
    # The module is a PREVIEW artifact, not a Node tool, and the flags say so:
    #   -sMODULARIZE=1 -sEXPORT_ES6=1   the page does `import createModule from './tessera_diagnostics.js'`
    #                                   with no bundler; MODULARIZE keeps the module off `window`.
    #   -sENVIRONMENT=web,node          a browser page and, for CI, the emsdk Node that drives the parity
    #                                   gate. Deliberately NOT `node` alone: the parity gate would then be
    #                                   proving an artifact the page cannot load.
    #   -sALLOW_MEMORY_GROWTH=1         the module allocates per Run (a document, a parse tree); a fixed
    #                                   heap would fail on a large file instead of growing.
    #   --no-entry                      there is no `main`: the module is a library of exports called by
    #                                   the page, not a program.
    #   -sEXPORTED_FUNCTIONS            the two exports `wasm_entry.cpp` defines, plus the malloc/free
    #                                   prefix emscripten needs to hand the page a pointer.
    # NO NODERAWFS here: a browser has no synchronous host filesystem, so it is undefined there and
    # would defeat the point of a self-contained module (docs/design/compiler-wasm.md section 2.1
    # explains why the flag must never leak between the two artifacts). This module never reads a file.
    add_executable(tessera_diagnostics_wasm ${_tessera_diagnostics_sources})
    target_link_libraries(tessera_diagnostics_wasm PRIVATE tessera_message_format tessera_harness)
    target_include_directories(tessera_diagnostics_wasm
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_link_libraries(tessera_diagnostics_wasm PRIVATE
        tessera_codegen
        tessera_ir_ids
        tessera_lowering)
    set_target_properties(tessera_diagnostics_wasm PROPERTIES OUTPUT_NAME tessera_diagnostics)
    target_link_options(tessera_diagnostics_wasm PRIVATE
        --no-entry
        -sMODULARIZE=1
        -sEXPORT_ES6=1
        -sEXPORT_NAME=createTesseraDiagnostics
        -sENVIRONMENT=web,node
        -sALLOW_MEMORY_GROWTH=1
        -sEXPORTED_FUNCTIONS=["_tessera_diagnostics_json","_tessera_project_begin","_tessera_project_set_entry","_tessera_project_add_source","_tessera_project_add_stylesheet","_tessera_project_add_package","_tessera_project_set_services","_tessera_project_set_catalog","_tessera_project_set_catalog_path","_tessera_project_set_preview_catalog","_tessera_project_set_theme","_tessera_free","_malloc","_free"]
        -sEXPORTED_RUNTIME_METHODS=["UTF8ToString","lengthBytesUTF8","stringToUTF8"])
endif ()

# The browser scene-preview module (issue #166, P2 of docs/design/reference-equantic-ui.md section
# 7.4): the same front end, lowering, evaluator, stylesheet engine and Yoga layout the native harness
# runs, behind one C export the preview page calls with the textarea contents in memory, returning the
# canonical UiSnapshot document of docs/specs/automation-ids-v1.md section 5.2.
#
# It is shaped like the diagnostics module above, and for the same reasons: host builds compile the
# sources as an OBJECT library (no `main`, so it cannot be an executable there) which keeps the entry
# point type-checked on the ordinary Windows/Linux lanes, and only an Emscripten build links them into
# a module. The sources are listed once and shared by both branches.
#
# The driver (`scene_preview.cpp`) is separate from the native CLI binary on purpose: the CLI target
# (`tessera_codegen_cli`) is what the `wasm-compiler` preset builds for P0's IR parity, and adding the
# engine to it would drag Yoga and the text stack into that artifact. The shared thing is the driver,
# not the executable.
set(_tessera_scene_preview_sources
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_evaluate.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_preview.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_prepare.cpp
    # The author-stylesheet choice (issue #390): which sheet a preview compiles, and its diagnostics.
    # One TU so `prepare_scene`, the canvas session and the input path cannot disagree.
    #
    # It scans a `*.module.css` before compiling it (issue #463), so every target that compiles this
    # list names `tessera_css_module` directly. The scanner is already reachable through
    # `tessera_lowering` (which uses it for the same reason), but the preview must not depend on
    # that: a unit that includes `css_module/module_scan.hpp` says so on its own link line.
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_stylesheet.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_build.cpp
    # The IR -> scene walk, split out of `scene_build.cpp` when conditional and repeated children
    # (issue #389) pushed that file past the size limit: one TU per node, one per child set.
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_build_walk.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_build_children.cpp
    # A user component instance (issue #594): props, the callee's own scope, and `Slot` splicing.
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_build_instance.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_build_dynamic.cpp
    # The library-Form collection of the scene walk (issue #1140 item 4): seeds, Field
    # rules and submit/reset button ownership for the session's form binding.
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_form.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_layout.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_state.cpp
    # The default-locale catalog a `message` read formats with (#1105, #1120).
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_messages.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_session.cpp
    # The posture/viewport/theme relayout entry points, split out of `scene_session.cpp` for size.
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_session_relayout.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_session_lookup.cpp
    # `useReducedMotion()` in the preview (#1316): the viewer's motion flag, split out for size.
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_session_motion.cpp
    # The state cells as values (`state()`, `capture()`), split out of `scene_session.cpp` for size.
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_session_state.cpp
    # The scene-event bindings (issue #168, P4): which IR handler a node's event runs. Split out of
    # `scene_session.cpp`, which is at its size budget.
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_session_events.cpp
    # Typed text (issue #601): the edit controller and `TextInputRuntime` bound to each text field.
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_session_text.cpp
    # The library-Form binding (issue #1140 item 4): a real `forms::Form` controller per Form,
    # so a `form::submit`/`form::reset` click runs the generated submit/reset path.
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_session_form.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_session_form_run.cpp
    # `onSizeChange` in the preview (ADR-041 item 3, issue #694): the observations, the
    # `SizeChangeEvent` record and the settle loop's relayout hook.
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_session_size_change.cpp
    # The session's behavior wiring (ADR-064 item 7, spike #658), split out when it pushed
    # `scene_session.cpp` past the source-size limit.
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_session_behavior.cpp
    # Async effects in the preview (ADR-104): `useAsyncEffect` runs split at their `await`
    # actions, resumed by `PreviewSession::advance()`. Split out for size.
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_session_effects.cpp
    # Sync effects and their timers in the preview (ADR-104): `useEffect` bodies run whole,
    # `setTimeout`/`setInterval`/`useNow` arm the session's TimerHost stack. Split out for size.
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_session_timers.cpp
    # The pending-UI preview (issue #657): a deterministic resource double per `useResource`, driven
    # by the page or a test, behind the boundary the build walk shows.
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_pending.cpp
    # The designer's override layer (issue #536): its data and history, and how it reaches the tree.
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_override.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_session_override.cpp
    # `platform.event` (issue #446): the injector-driven lifecycle and Back/Volume delivery, shared
    # by the scripted run (`tessera_input_json`) and the canvas session.
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_platform.cpp
    # The style inspector's cascade query over a laid-out tree (issue #171): shared by the canvas
    # session's `inspect()` and the MCP `query_style` tool, which has no session and no GPU.
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_style_info.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_interaction.cpp)

# The persistent canvas session (#388): the tree a pointer event feeds and a frame paints. It is
# NOT in the list above because it links `scene_frame.cpp` (it paints) and the snapshot driver must
# stay free of the GPU/paint stack - the same separation `tessera_scene_frame_entry` makes below.
#
# `scene_canvas_inspect.cpp` is the style inspector's query (issue #171, designer-protocol-v1
# section 9.1): it reads the cascade and the tree and returns a value, so it lives beside the
# session that owns both rather than in the report serializer.
#
# The `scene_canvas_patch_*.cpp` units are `source.patch` (issue #171, section 10.2): the commit's
# edit list. They are split by the language each destination parses - JSX for `inline`, CSS for
# `class`, JSON for `token` - because the only thing they share is the edit list they produce.
set(_tessera_canvas_session_sources
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_canvas_session.cpp
    # The animation driver (issue #603): the production animation runtime and FramePipeline over the
    # session's tree, advanced by the page's frame clock.
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_canvas_motion.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_canvas_text.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_canvas_session_caret.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_canvas_platform.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_canvas_inspect.cpp
    # The override operations the page calls (issue #536) and their reports.
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_canvas_override.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/canvas_override_report.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_canvas_patch.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_canvas_patch_query.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_canvas_theme.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_canvas_patch_inline.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_canvas_patch_class.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/scene_canvas_patch_token.cpp)

# The preview's text stack (issue #387): the production FreeType/HarfBuzz/atlas path, loaded from font
# BYTES the caller supplies (the page fetches them; the CLI reads the same shipped file).
#
# Listed separately from `_tessera_scene_preview_sources` for the same reason
# `_tessera_canvas_session_sources` is: it links `tessera_gpu` (the atlas uploads page textures), and
# the P2 snapshot driver's null-RHI claim depends on that library never appearing in its link line.
# Every target that paints a frame adds this list; the snapshot targets do not.
set(_tessera_preview_text_sources
    ${PROJECT_SOURCE_DIR}/tools/codegen/preview_text.cpp)

if (NOT EMSCRIPTEN)
    # The driver as a library, so the parity test (tests/parity) can run the very same evaluation
    # and input session the module exports instead of a second copy of the stage order. The OBJECT
    # library below and the CLI both link it; linking rather than re-listing the sources is what
    # keeps "the native half" and "the Wasm half" one build of one implementation.
    add_library(tessera_scene_preview STATIC ${_tessera_scene_preview_sources})
    target_link_libraries(tessera_scene_preview PRIVATE tessera_message_format tessera_harness
                                                         tessera_appfw_core)
    target_include_directories(tessera_scene_preview PUBLIC ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_link_libraries(tessera_scene_preview PUBLIC
        tessera_automation_scene
        # The preview drives the same `behavior::Instance` the generated base does (ADR-064 item 7),
        # so the engine behavior library is a real dependency, not an optional one.
        tessera_behavior
        tessera_css_module
        # The preview's form binding drives the same `forms::Form` the generated base does
        # (issue #1140 item 4), so the forms library is a real dependency, not an optional one.
        tessera_forms
        tessera_ir_eval
        tessera_text_edit
        tessera_ir_ids
        tessera_layout
        tessera_lowering
        tessera_scene
        tessera_style)

    # The canvas session driver, compiled once: every scene_canvas_* test used to list these
    # sources itself, so ~30 targets built the same objects (about half of a full build's compile
    # time). It paints, so it links the GPU stack; the snapshot targets must not link it.
    add_library(tessera_canvas_session STATIC ${_tessera_canvas_session_sources})
    target_link_libraries(tessera_canvas_session PUBLIC
        tessera_scene_preview
        tessera_gpu
        tessera_paint
        tessera_rhi
        tessera_rhi_null
        tessera_frame
        tessera_runtime)

    add_library(tessera_scene_preview_entry OBJECT
        ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_scene_entry.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/css_diagnostics_report.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_project_stage.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_project_exports.cpp)
    target_include_directories(tessera_scene_preview_entry
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_link_libraries(tessera_scene_preview_entry PRIVATE tessera_scene_preview)

    # The GPU half as an OBJECT library too (issue #167). `scene_frame.cpp` is the file the browser
    # module's frame entry calls, and it is deliberately *not* part of the P2 OBJECT library above:
    # that one exists to keep the snapshot driver on the null RHI, and linking tessera_gpu/paint into
    # it would quietly break the claim the P2 gate is about. Compiling it here keeps its RHI-only
    # code (no webgpu.h, no Vulkan header) type-checked on the ordinary Windows/Linux lanes.
    add_library(tessera_scene_frame_entry OBJECT
        ${PROJECT_SOURCE_DIR}/tools/codegen/scene_frame.cpp
        ${_tessera_preview_text_sources}
        ${_tessera_scene_preview_sources})
    target_link_libraries(tessera_scene_frame_entry PRIVATE tessera_message_format tessera_harness)
    target_include_directories(tessera_scene_frame_entry
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_link_libraries(tessera_scene_frame_entry PRIVATE
        tessera_appfw_core
        tessera_behavior
        tessera_automation_scene
        tessera_css_module
        tessera_forms
        tessera_gpu
        tessera_ir_eval
        tessera_text_edit
        tessera_ir_ids
        tessera_layout
        tessera_lowering
        tessera_paint
        tessera_scene
        tessera_style)

    # `wasm_canvas_entry.cpp` is Emscripten-only in its body (it includes the WebGPU device header),
    # so the host lane cannot compile it. Its ABI and its report serializer therefore live here as a
    # plain function the Wasm build calls, and the host lane compiles *that* - the same
    # "type-check the entry on every push" rule P1 and P2 followed, adapted to a header the host
    # cannot see.
    add_library(tessera_canvas_report OBJECT
        ${PROJECT_SOURCE_DIR}/tools/codegen/canvas_report.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/css_diagnostics_report.cpp
        # The debug overlay document (issue #433): the hinge band and the safe areas the running tree
        # was laid out against, serialized from `WindowMetrics`. Pure over its argument, so the host
        # lanes type-check it without a device.
        ${PROJECT_SOURCE_DIR}/tools/codegen/canvas_overlay_report.cpp
        # The ABI argument parsing (issue #444) is host-buildable on purpose: it includes no
        # Emscripten and no WebGPU header, so listing it here is what makes the host lanes
        # type-check the one file a signature change lands in. `wasm_canvas_support.cpp` (issue
        # #390) is here for the same reason - `clear_canvas` and the pointer vocabulary are pure
        # over their arguments.
        ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_canvas_request.cpp
        # The viewport limits (issue #690) are pure over their arguments: no device, no font, no
        # session. Split out of `wasm_canvas_request.cpp` so `canvas_viewport_limit_tests` can link
        # the rule alone; both the page's clamp and the module's cite the same numbers.
        ${PROJECT_SOURCE_DIR}/tools/codegen/canvas_viewport_request.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_canvas_support.cpp
        ${_tessera_canvas_session_sources})
    target_link_libraries(tessera_canvas_report PRIVATE tessera_message_format tessera_harness)
    target_include_directories(tessera_canvas_report
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_link_libraries(tessera_canvas_report PRIVATE
        tessera_appfw_core
        tessera_automation_scene
        tessera_css_module
        tessera_forms
        tessera_gpu
        tessera_ir
        tessera_ir_eval
        tessera_text_edit
        tessera_ir_ids
        tessera_layout
        tessera_lowering
        tessera_paint
        tessera_rhi
        tessera_scene
        tessera_style
        tessera_frame
        tessera_runtime)
    # The session paints, so it needs `scene_frame.cpp` compiled into this OBJECT library too; it is
    # deliberately not a link dependency because that target is an OBJECT library as well.
    target_sources(tessera_canvas_report PRIVATE
        ${PROJECT_SOURCE_DIR}/tools/codegen/scene_frame.cpp
        ${_tessera_preview_text_sources}
        ${_tessera_scene_preview_sources})

    # The native half of the parity gate: `tessera_scene_preview --scene-json OUT FILE.tsx` prints the
    # same document the module returns, so scripts/ci/scene_snapshot_parity.py can compare two
    # artifacts instead of two implementations.
    add_executable(tessera_scene_preview_cli
        ${PROJECT_SOURCE_DIR}/tools/codegen/scene_preview_main.cpp
        # The shared folder loader for `--project` (the same units `tessera_preview` links).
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
    target_link_libraries(tessera_scene_preview_cli PRIVATE tessera_message_format tessera_harness)
    target_include_directories(tessera_scene_preview_cli
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_link_libraries(tessera_scene_preview_cli PRIVATE tessera_scene_preview tessera_schema)
    set_target_properties(tessera_scene_preview_cli PROPERTIES OUTPUT_NAME tessera_scene_preview)

    # The in-process TSX runner (`tessera_tsx`): build a source (or a project folder), settle it,
    # drive it with a step script, and report state/ran/unrun/diagnostics/profile as text or one
    # JSON document. A sibling binary rather than a verb on `tessera_scene_preview` because that
    # CLI's documents are byte-compared parity artifacts; the driver and folder loader are shared,
    # not the binary. The runner library carries the step execution and the report so the CLI test
    # can pin the JSON schema without a subprocess.
    set(_tessera_tsx_runner_sources
        ${PROJECT_SOURCE_DIR}/tools/codegen/tsx_run.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/tsx_steps.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/tsx_report.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/tsx_profile.cpp)
    add_library(tessera_tsx_runner STATIC ${_tessera_tsx_runner_sources})
    target_include_directories(tessera_tsx_runner
        PUBLIC ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_link_libraries(tessera_tsx_runner PUBLIC tessera_scene_preview tessera_schema)

    add_executable(tessera_tsx_cli
        ${PROJECT_SOURCE_DIR}/tools/codegen/tsx_main.cpp
        # The shared folder loader for `--project` (the same units `tessera_preview` links).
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
    target_link_libraries(tessera_tsx_cli PRIVATE tessera_message_format tessera_harness)
    target_include_directories(tessera_tsx_cli PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_link_libraries(tessera_tsx_cli PRIVATE tessera_tsx_runner)
    set_target_properties(tessera_tsx_cli PROPERTIES OUTPUT_NAME tessera_tsx)

    # The runner's contract, driven through the built binary (the
    # `scene_failure` subprocess pattern): scripted clicks move state, `--json` is parsed and
    # asserted on cells, the profile sums, sandbox/budget refuse by name.
    foreach(_tsx_suite tsx_cli tsx_cli_limits)
        add_executable(${_tsx_suite}_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/${_tsx_suite}_tests.cpp)
        target_include_directories(${_tsx_suite}_tests PRIVATE
            ${PROJECT_SOURCE_DIR}/tools/codegen ${PROJECT_SOURCE_DIR}/tests/unit)
        target_link_libraries(${_tsx_suite}_tests PRIVATE tessera_harness)
        target_compile_definitions(${_tsx_suite}_tests PRIVATE
            TESSERA_TSX_SAMPLE_DIR="${PROJECT_SOURCE_DIR}/samples/parity-demo")
        add_dependencies(${_tsx_suite}_tests tessera_tsx_cli)
        add_test(NAME ${_tsx_suite}
            COMMAND ${_tsx_suite}_tests $<TARGET_FILE:tessera_tsx_cli>
                    ${CMAKE_CURRENT_BINARY_DIR}/${_tsx_suite}_tests-work)
    endforeach()

    # The GPU half (issue #167, P3 of docs/design/reference-equantic-ui.md section 7.4): the same
    # prepared scene, painted through an RHI device. Kept in its own sources list and its own
    # executable because it links `tessera_gpu` and `tessera_paint`; the snapshot driver must stay
    # free of both, so the P2 parity gate keeps proving the null-RHI claim.
    #
    #   tessera_scene_frame_cli      native: renders a PNG through Vulkan (the lavapipe reference on
    #                               the Linux lane) or records the command stream on the null backend.
    #                               The image the browser canvas is compared against comes from here.
    add_executable(tessera_scene_frame_cli
        ${PROJECT_SOURCE_DIR}/tools/codegen/scene_frame_main.cpp
        # The shared folder loader for `--project` (the same units `tessera_preview` links).
        ${PROJECT_SOURCE_DIR}/tools/codegen/project_load.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/project_config.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/project_identity.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/project_assets.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_catalog.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/package_version.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/scene_failure.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/diagnose.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/diagnostics_json.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/diagnostic_record.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/scene_frame.cpp
        ${_tessera_preview_text_sources}
        ${_tessera_scene_preview_sources})
    target_link_libraries(tessera_scene_frame_cli PRIVATE tessera_message_format tessera_harness)
    target_include_directories(tessera_scene_frame_cli
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_link_libraries(tessera_scene_frame_cli PRIVATE
        tessera_appfw_core
        tessera_behavior
        tessera_automation_scene
        tessera_css_module
        tessera_forms
        tessera_gpu
        tessera_harness_image
        tessera_ir_eval
        tessera_text_edit
        tessera_ir_ids
        tessera_layout
        tessera_lowering
        tessera_paint
        tessera_rhi_null
        tessera_scene
        tessera_schema
        tessera_style)
    set_target_properties(tessera_scene_frame_cli PROPERTIES OUTPUT_NAME tessera_scene_frame)

    # The headless design-time capture CLI (`tessera_preview`): one persistent session over a .tsx
    # path, a click script, and one PNG per requested manual-clock time. It is the native sibling
    # of the Studio's browser preview: the same evaluation, the same session and the same motion
    # driver, without a window or a wall clock. Kept beside `tessera_scene_frame` (not a verb on
    # `tessera_scene_preview`) because it links the canvas session, which paints.
    add_executable(tessera_preview_cli
        ${PROJECT_SOURCE_DIR}/tools/codegen/scene_capture_main.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/scene_capture.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/project_load.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/project_config.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/project_identity.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/project_assets.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_catalog.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/package_version.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/scene_failure.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/diagnose.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/diagnostics_json.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/diagnostic_record.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/scene_frame.cpp
        ${_tessera_preview_text_sources}
        ${_tessera_canvas_session_sources}
        ${_tessera_scene_preview_sources})
    target_link_libraries(tessera_preview_cli PRIVATE tessera_message_format tessera_harness)
    target_include_directories(tessera_preview_cli
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_link_libraries(tessera_preview_cli PRIVATE
        tessera_appfw_core
        tessera_behavior
        tessera_automation_scene
        tessera_css_module
        tessera_forms
        tessera_gpu
        tessera_harness_image
        tessera_ir_eval
        tessera_text_edit
        tessera_ir_ids
        tessera_layout
        tessera_lowering
        tessera_paint
        tessera_rhi_null
        tessera_scene
        tessera_style
        tessera_frame
        tessera_runtime
        tessera_schema)
    set_target_properties(tessera_preview_cli PROPERTIES OUTPUT_NAME tessera_preview)
    if (TESSERA_BUILD_VULKAN)
        target_link_libraries(tessera_preview_cli PRIVATE tessera_rhi_vulkan)
        target_compile_definitions(tessera_preview_cli PRIVATE
            TESSERA_SCENE_FRAME_HAS_VULKAN=1)
    endif ()
    # The reference lane is a lavapipe render, so this binary must be able to open a Vulkan device;
    # a build without the Vulkan backend still produces it, and `--backend null` is then the only
    # mode (the CLI says so instead of failing silently).
    #
    # The guard is the root `TESSERA_BUILD_VULKAN` option, not `TARGET tessera_rhi_vulkan`: this
    # directory is processed before `src/rendering/backend/vulkan`, so a TARGET test here is always
    # false and the binary would silently lose its reference backend.
    if (TESSERA_BUILD_VULKAN)
        target_link_libraries(tessera_scene_frame_cli PRIVATE tessera_rhi_vulkan)
        target_compile_definitions(tessera_scene_frame_cli PRIVATE
            TESSERA_SCENE_FRAME_HAS_VULKAN=1)
    endif ()

    # The pixel comparison, split out so `scripts/ci/scene_frame_parity.py --compare` can drive the
    # repository's one tolerance implementation instead of re-deriving SSIM/deltaE in Python.
    add_executable(tessera_scene_frame_compare
        ${PROJECT_SOURCE_DIR}/tools/codegen/scene_frame_compare.cpp)
    target_include_directories(tessera_scene_frame_compare
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_link_libraries(tessera_scene_frame_compare PRIVATE
        tessera_golden
        tessera_harness_image)
    set_target_properties(tessera_scene_frame_compare PROPERTIES
        OUTPUT_NAME tessera_scene_frame_compare)
else ()
    # Same flag set as the diagnostics module, with the one difference the artifact needs: nothing
    # here reads a file either, so NODERAWFS is absent for the same documented reason
    # (docs/design/compiler-wasm.md section 2.1).
    add_executable(tessera_scene_preview_wasm
        ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_scene_entry.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/css_diagnostics_report.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_project_stage.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_project_exports.cpp
        ${_tessera_scene_preview_sources})
    target_link_libraries(tessera_scene_preview_wasm PRIVATE tessera_message_format tessera_harness)
    target_include_directories(tessera_scene_preview_wasm
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_link_libraries(tessera_scene_preview_wasm PRIVATE
        tessera_appfw_core
        tessera_behavior
        tessera_automation_scene
        tessera_css_module
        tessera_forms
        tessera_ir_eval
        tessera_text_edit
        tessera_ir_ids
        tessera_layout
        tessera_lowering
        tessera_scene
        tessera_style)
    set_target_properties(tessera_scene_preview_wasm PROPERTIES OUTPUT_NAME tessera_scene_preview)
    target_link_options(tessera_scene_preview_wasm PRIVATE
        --no-entry
        -sMODULARIZE=1
        -sEXPORT_ES6=1
        -sEXPORT_NAME=createTesseraScenePreview
        -sENVIRONMENT=web,node
        -sALLOW_MEMORY_GROWTH=1
        -sEXPORTED_FUNCTIONS=["_tessera_scene_json","_tessera_input_json","_tessera_css_diagnostics_json","_tessera_project_begin","_tessera_project_set_entry","_tessera_project_add_source","_tessera_project_add_stylesheet","_tessera_project_add_package","_tessera_project_set_services","_tessera_project_set_catalog","_tessera_project_set_catalog_path","_tessera_project_set_preview_catalog","_tessera_project_set_theme","_tessera_free","_malloc","_free"]
        -sEXPORTED_RUNTIME_METHODS=["UTF8ToString","lengthBytesUTF8","stringToUTF8"])

    # The canvas module (issue #167, P3): the same prepared scene plus the GPU half, drawing through
    # the WebGPU device the page created. Only Emscripten can build it, because only there does
    # `tessera_webgpu` exist (`<webgpu/webgpu.h>` comes from the emdawnwebgpu port).
    #
    # It is a SEPARATE module from the P2 one on purpose, and the page loads both: the snapshot page
    # must keep working in a browser without WebGPU (design section 7.5 names that risk), and a
    # single module whose import fails would take the snapshot view down with the canvas.
    #
    # `-sEXPORTED_FUNCTIONS` mirrors the P2 ABI plus the device handover, and the two functions the
    # page needs to run a frame. No NODERAWFS: nothing here reads a file (section 2.1).
    add_executable(tessera_canvas_wasm
        ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_canvas_entry.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_canvas_query.cpp
        # The keyboard and text exports (issues #388, #601), split out of the entry for the size limit.
        ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_canvas_text_entry.cpp
        # The override layer's exports (issue #536): they change the running tree's style, so they
        # are not queries, but they never own the session either.
        ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_canvas_override.cpp
        # `platform.event` (issue #446): the engine side of a device profile's buttons and events.
        ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_canvas_platform.cpp
        # The page's animation clock (issue #603): `tessera_canvas_tick`.
        ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_canvas_motion.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_canvas_support.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_canvas_font.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/canvas_report.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/css_diagnostics_report.cpp
        # The debug overlay document (issue #433): the hinge band and the safe areas the running tree
        # was laid out against, which `_tessera_canvas_overlay` reports.
        ${PROJECT_SOURCE_DIR}/tools/codegen/canvas_overlay_report.cpp
        # The ABI argument parsing (issue #444), split out of `wasm_canvas_entry.cpp` when the live
        # edit's `apply` export pushed it past the size limit. It is Emscripten-free and WebGPU-free
        # on purpose, so the parsing rules are type-checked on the host lanes too.
        ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_canvas_request.cpp
        # The viewport limits (issue #690): the clamp `set_viewport` applies, in the unit that holds
        # no device and no font.
        ${PROJECT_SOURCE_DIR}/tools/codegen/canvas_viewport_request.cpp
        # The skin's safe area as the ABI receives it (issue #171's skins slice), split out for the
        # same reason and on a real boundary: it is pure over its arguments, so the host lanes can
        # test the refusal rules without linking the GPU text stack.
        ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_canvas_safe_area.cpp
        # The project staging shared with the other two modules: `tessera_canvas_apply` evaluates the
        # project the page staged through these exports.
        ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_project_stage.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_project_exports.cpp
        # Painting a frame into the page's canvas texture, split from the entry for the same reason
        # and on a real boundary: these functions take the device and the tree they paint, so they
        # cannot reach the module's globals, and the entry no longer has to include the WebGPU
        # target-creation header.
        ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_canvas_paint.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/scene_frame.cpp
        ${_tessera_preview_text_sources}
        ${_tessera_canvas_session_sources}
        ${_tessera_scene_preview_sources})
    target_link_libraries(tessera_canvas_wasm PRIVATE tessera_message_format tessera_harness)
    target_include_directories(tessera_canvas_wasm
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_link_libraries(tessera_canvas_wasm PRIVATE
        tessera_appfw_core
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
        tessera_scene
        tessera_style
        tessera_webgpu
        tessera_frame
        tessera_runtime)
    set_target_properties(tessera_canvas_wasm PROPERTIES OUTPUT_NAME tessera_canvas)
    target_link_options(tessera_canvas_wasm PRIVATE
        --no-entry
        -sMODULARIZE=1
        -sEXPORT_ES6=1
        -sEXPORT_NAME=createTesseraCanvas
        -sENVIRONMENT=web,node
        -sALLOW_MEMORY_GROWTH=1
        # `_tessera_canvas_apply` is the live edit's export (issue #444): the same evaluation the
        # `run` export performs, answered with `changed` and the state-carry split so an auto-apply
        # of unchanged text costs no frame and a failed one keeps the last good picture.
        # `_tessera_canvas_pick` is the picker overlay's query (issue #171): what is under a point,
        # answered without dispatching, so arming the picker cannot move `:hover` or cost a frame.
        # `_tessera_canvas_style` is the style inspector's query (issue #171): the computed style,
        # the matched rules with their provenance, and the box of one node.
        # `_tessera_canvas_patch` is the commit's query (issue #171): the `source.patch` edit list
        # and base versions for one node and destination, produced without writing anything.
        # `_tessera_canvas_set_theme` hands the theme asset over for the `token` destination.
        # `_tessera_canvas_override` and `_tessera_canvas_settle` are the override layer (issue #536):
        # set/clear/revert/undo/redo on the running tree, and the commit's round-trip check.
        -sEXPORTED_FUNCTIONS=["_tessera_project_begin","_tessera_project_set_entry","_tessera_project_add_source","_tessera_project_add_stylesheet","_tessera_project_add_package","_tessera_project_set_services","_tessera_project_set_catalog","_tessera_project_set_catalog_path","_tessera_project_set_preview_catalog","_tessera_project_set_theme","_tessera_canvas_apply","_tessera_canvas_pointer","_tessera_canvas_key","_tessera_canvas_text","_tessera_canvas_pick","_tessera_canvas_style","_tessera_canvas_patch","_tessera_canvas_override","_tessera_canvas_settle","_tessera_canvas_platform_event","_tessera_canvas_set_theme","_tessera_canvas_set_safe_area","_tessera_canvas_overlay","_tessera_canvas_tick","_tessera_canvas_draw","_tessera_canvas_reset","_tessera_canvas_resource","_tessera_canvas_set_font","_tessera_canvas_font_status","_tessera_webgpu_set_device","_tessera_free","_malloc","_free"]
        # `WebGPU` is the emdawnwebgpu port's handle table: the page needs `WebGPU.importJsDevice` and
        # `importJsQueue` to turn a JS GPUDevice/GPUQueue into the integer handles the C ABI takes.
        # `HEAPU8` is the view the page writes font bytes through (issue #387): `_malloc` returns a
        # pointer into the module's linear memory, and without the view exported the page has nowhere to
        # put the bytes - the handover fails with "no HEAPU8" rather than a wrong picture.
        -sEXPORTED_RUNTIME_METHODS=["UTF8ToString","lengthBytesUTF8","stringToUTF8","WebGPU","HEAPU8"])
endif ()

# Goldens of the generated base (`<Component>.g.hpp`) live here; they are written by the
# `--write` mode of their test and are generated from IR, never hand-edited.
#
# ADR-040 (issue #218): a migrated family has no compiled sample library any more. Its developer
# class is the hand-written `tests/unit/codegen_base/fixtures/<Component>.hpp` and the generated
# base is either the committed golden under this directory or a build-time artifact.
set(_tessera_codegen_golden_dir ${PROJECT_SOURCE_DIR}/tests/golden/codegen)

# Callback-forwarding fixture (issue #286), generated from TSX in lowering_callback_forward_tests.
# Same deliberate golden path: `lowering_callback_forward_tests --write` owns ForwardWrap.g.hpp,
# ForwardCounter.g.hpp and ForwardOuter.g.hpp. ADR-040 (#218): the developer classes are the
# hand-written tests/unit/codegen_base/fixtures/Forward*.hpp, so no sample library is compiled.
#
# Per-branch and per-item component instances (issue #231, docs/design/compiler-node-state.md):
# `codegen_instances_tests --write` owns tests/golden/codegen/instances/{Row,Page}.g.hpp.
set(_tessera_codegen_instances_golden_dir ${_tessera_codegen_golden_dir}/instances)

# Library Button fixture (issue #239), generated from packages/tessera-ui/Button.tsx and a demo that
# imports it, in library_button_lowering_tests. Same deliberate golden path:
# `library_button_lowering_tests --write` owns Button.g.hpp and ButtonDemo.g.hpp; the developer
# classes are tests/unit/codegen_base/fixtures/Button*.hpp (ADR-040, #218).

# Library SafeArea fixture (issue #223), generated from packages/tessera-ui/SafeArea.tsx and a demo
# that imports it, in library_safe_area_lowering_tests. Same deliberate golden path:
# `library_safe_area_lowering_tests --write` owns SafeArea.g.hpp, SafeAreaDemo.g.hpp and
# SafeAreaOptions.g.hpp; the developer classes are the fixtures under codegen_base/fixtures.

# onSizeChange fixture (ADR-041 slice 5), generated from the hand-built IR in
# codegen_size_change_tests. Same deliberate golden path: `codegen_size_change_tests --write` owns
# Watcher.g.hpp and WatchPage.g.hpp. The runtime test links tessera_layout for LayoutObservation.

# Compiler demo (ADR-040): the generated base `Demo.g.hpp` is written into the build directory from
# Demo.tsx by the CLI in base mode; the developer class `Demo.hpp/.cpp` is committed under
# samples/compiler-demo and compiled from there.
#
# The generation runs the target-built `tessera_codegen_cli` ON THE HOST at build time, so it is
# host-only: a cross-compiling build (Android/iOS) would try to execute a target binary. Generators
# run on the host, never the target (same rule as the embedded-asset generator); mobile builds skip
# the demo entirely and the host platforms cover it.
if (NOT CMAKE_CROSSCOMPILING)
set(_tessera_codegen_demo_dir ${CMAKE_CURRENT_BINARY_DIR}/samples/compiler-demo)
set(_tessera_codegen_demo_src ${PROJECT_SOURCE_DIR}/samples/compiler-demo)
add_custom_command(
    OUTPUT ${_tessera_codegen_demo_dir}/Demo.g.hpp
    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_codegen_demo_dir}
    COMMAND $<TARGET_FILE:tessera_codegen_cli> --write
            --out ${_tessera_codegen_demo_dir} --namespace demo
            ${_tessera_codegen_demo_src}/Demo.tsx
    DEPENDS tessera_codegen_cli
            ${_tessera_codegen_demo_src}/Demo.tsx
            ${_tessera_codegen_demo_src}/demo.css
    COMMENT "Generating the compiler demo base"
    VERBATIM)

add_library(tessera_compiler_demo STATIC ${_tessera_codegen_demo_src}/Demo.cpp
    ${_tessera_codegen_demo_dir}/Demo.g.hpp)
target_include_directories(tessera_compiler_demo PUBLIC
    ${_tessera_codegen_demo_src} ${_tessera_codegen_demo_dir})
target_link_libraries(tessera_compiler_demo PUBLIC tessera_scene tessera_text_edit
    tessera_animation)
endif ()

if (TESSERA_BUILD_TESTS)
    enable_testing()
    find_package(Threads REQUIRED)

    add_executable(codegen_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_tests.cpp)

    target_link_libraries(codegen_tests PRIVATE
        tessera_codegen
        Threads::Threads)

    add_test(NAME codegen_generate COMMAND codegen_tests)

    # ADR-040 generated base (issue #157): shape, golden and determinism of the CRTP header.
    add_executable(codegen_base_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base_tests.cpp)
    target_link_libraries(codegen_base_tests PRIVATE tessera_codegen)
    target_compile_definitions(codegen_base_tests PRIVATE
        TESSERA_CODEGEN_GOLDEN_DIR="${_tessera_codegen_golden_dir}")
    add_test(NAME codegen_base_generate COMMAND codegen_base_tests)

    # ADR-050 section 3.1 (AF5, issue #177): the `useService<T>()` lowering. The generated base
    # resolves each declared requirement once at mount and exposes `service<T>()`; an undeclared
    # service is `TESSERA_CG_SERVICE_UNDECLARED`. The goldens live in
    # tests/golden/codegen/services/, a NEW directory: every pre-existing `.g.hpp` stays
    # byte-identical because emission is conditional on the component having a requirement.
    add_executable(codegen_services_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_services_tests.cpp)
    target_link_libraries(codegen_services_tests PRIVATE tessera_codegen)
    target_compile_definitions(codegen_services_tests PRIVATE
        TESSERA_CODEGEN_GOLDEN_DIR="${_tessera_codegen_golden_dir}")
    add_test(NAME codegen_services_generate COMMAND codegen_services_tests)

    # ADR-056 slice 1 (issue #441): which cells each dynamic binding reads. The analysis lives in
    # src/ and is internal to the library, so this test adds the private source directory.
    add_executable(codegen_binding_reads_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_binding_reads_tests.cpp)
    target_link_libraries(codegen_binding_reads_tests PRIVATE tessera_codegen)
    target_include_directories(codegen_binding_reads_tests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${PROJECT_SOURCE_DIR}/tests/unit)
    add_test(NAME codegen_binding_reads COMMAND codegen_binding_reads_tests)

    # A Button's text-only children are its `label` prop; the native generator must paint it (the
    # counter template drew empty buttons). Hand-built IR over the generator and the read-set
    # analysis, so it also needs the private source directory.
    add_executable(codegen_button_label_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_button_label_tests.cpp)
    target_link_libraries(codegen_button_label_tests PRIVATE tessera_codegen)
    target_include_directories(codegen_button_label_tests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src)
    add_test(NAME codegen_button_label COMMAND codegen_button_label_tests)

    # Issue #834 (ADR-051 implementation note, ADR-056 decisions 1 and 5): generated record
    # equality, per-field dirty bits, and record list elements. The emission test owns the goldens
    # (`codegen_record_equality_tests --write`); a runtime test drives the generated base.
    set(_tessera_codegen_record_golden_dir ${_tessera_codegen_golden_dir}/record)
    add_executable(codegen_record_equality_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_record_equality_tests.cpp)
    target_link_libraries(codegen_record_equality_tests PRIVATE tessera_codegen tessera_ir)
    target_include_directories(codegen_record_equality_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_compile_definitions(codegen_record_equality_tests PRIVATE
        TESSERA_CODEGEN_RECORD_GOLDEN_DIR="${_tessera_codegen_record_golden_dir}")

    # Issue #1392: the TESSERA_IR_LARGE_RECORD byte estimate against the real sizeof of the
    # generated aggregates (libstdc++ only; lowering links no codegen, so this is where the two meet).
    add_executable(codegen_record_sizeof_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_record_sizeof_tests.cpp)
    target_link_libraries(codegen_record_sizeof_tests PRIVATE tessera_codegen tessera_lowering tessera_ir)
    target_include_directories(codegen_record_sizeof_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit
        ${PROJECT_SOURCE_DIR}/src/compiler/lowering/src)
    add_test(NAME codegen_record_sizeof COMMAND codegen_record_sizeof_tests)
    add_test(NAME codegen_record_equality COMMAND codegen_record_equality_tests)

    # The behavior: an equal record schedules nothing, a field change re-runs only the binding that
    # reads it, and a record list repaints one item. The developer class is the hand-written
    # `tests/unit/codegen_base/fixtures/record/FormPage.hpp` over the committed golden.
    if (EXISTS ${_tessera_codegen_record_golden_dir}/FormPage.g.hpp)
        add_executable(codegen_record_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_record_runtime_tests.cpp)
        target_include_directories(codegen_record_runtime_tests PRIVATE
            ${_tessera_codegen_record_golden_dir}
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures/record)
        target_link_libraries(codegen_record_runtime_tests PRIVATE tessera_scene)
        target_compile_features(codegen_record_runtime_tests PRIVATE cxx_std_23)
        add_test(NAME codegen_record_runtime COMMAND codegen_record_runtime_tests)
    endif ()


    # The developer class derives from the generated base and the generated thunks reach it.
    set(_tessera_codegen_base_golden_dir ${_tessera_codegen_golden_dir})
    set(_tessera_codegen_base_dev_dir ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base)
    if (EXISTS ${_tessera_codegen_base_golden_dir}/Sample.g.hpp)
        add_executable(codegen_base_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base_runtime_tests.cpp
            ${_tessera_codegen_base_dev_dir}/Sample.cpp)
        target_include_directories(codegen_base_runtime_tests PRIVATE
            ${_tessera_codegen_base_golden_dir} ${_tessera_codegen_base_dev_dir})
        target_link_libraries(codegen_base_runtime_tests PRIVATE
            tessera_scene tessera_text_edit tessera_animation)
        target_compile_features(codegen_base_runtime_tests PRIVATE cxx_std_23)
        add_test(NAME codegen_base_runtime COMMAND codegen_base_runtime_tests)

        # Compile-fail checks: a developer class without a required member, or with the wrong
        # signature, must fail to build with the contract message. The targets are excluded from
        # `all`; each test builds one and expects the static_assert text in the output.
        foreach (_variant IN ITEMS missing_member wrong_signature private_field)
            add_library(codegen_base_${_variant} OBJECT EXCLUDE_FROM_ALL
                ${_tessera_codegen_base_dev_dir}/${_variant}/instantiate.cpp)
            target_include_directories(codegen_base_${_variant} PRIVATE
                ${_tessera_codegen_base_golden_dir}
                ${_tessera_codegen_base_dev_dir}/${_variant})
            target_link_libraries(codegen_base_${_variant} PRIVATE tessera_scene)
            target_compile_features(codegen_base_${_variant} PRIVATE cxx_std_23)
        endforeach ()
        # These three cases are *negative compile* tests: each drives the whole build for one
        # fixture target, and all three drive the SAME build directory. Without a lock they
        # collide when ctest runs in parallel and one fails at random -- a different member of
        # the set each run, each passing in isolation (issue #353). One shared resource
        # serialises only these three.
        add_test(NAME codegen_base_missing_member_fails
            COMMAND ${CMAKE_COMMAND} --build ${PROJECT_BINARY_DIR} --config $<CONFIG>
                    --target codegen_base_missing_member)
        set_tests_properties(codegen_base_missing_member_fails PROPERTIES
            PASS_REGULAR_EXPRESSION "TESSERA_CG_MISSING_BINDING: component .Sample. needs .void sync"
            RESOURCE_LOCK tessera_codegen_negative_build)
        # The generator tool runs on the HOST at build time, so a cross-compiling build (Android,
        # iOS) skips the fixture compile, like the compiler demo above; the host lanes cover it.
        if (NOT CMAKE_CROSSCOMPILING)
            # Every emitter family (lists, virtual collections, vector icons) compiled in base mode: a
            # build-time tool writes the base headers of the shared fixtures, and one translation unit
            # per module instantiates them against hand-written developer classes.
            add_executable(codegen_base_emit_fixtures
                ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base_emit_fixtures.cpp)
            target_link_libraries(codegen_base_emit_fixtures PRIVATE tessera_codegen tessera_lowering
                tessera_jsx_frontend tessera_react_rules tessera_ir)
            set(_tessera_codegen_base_fixture_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_base_fixtures)
            set(_tessera_codegen_base_fixture_headers
                ${_tessera_codegen_base_fixture_dir}/dynamic/Dynamic.g.hpp
                ${_tessera_codegen_base_fixture_dir}/dvirt/DynamicVirtual.g.hpp
                ${_tessera_codegen_base_fixture_dir}/vlist/VirtualDemo.g.hpp
                ${_tessera_codegen_base_fixture_dir}/vicon/VectorIcon.g.hpp
                ${_tessera_codegen_base_fixture_dir}/compose/Card.g.hpp
                ${_tessera_codegen_base_fixture_dir}/compose/CardPage.g.hpp
                ${_tessera_codegen_base_fixture_dir}/compose/Watcher.g.hpp
                ${_tessera_codegen_base_fixture_dir}/compose/WatchPage.g.hpp
                ${_tessera_codegen_base_fixture_dir}/demo/Field.g.hpp
                ${_tessera_codegen_base_fixture_dir}/demo/FieldLabel.g.hpp
                ${_tessera_codegen_base_fixture_dir}/demo/FieldStatus.g.hpp
                ${_tessera_codegen_base_fixture_dir}/demo/FieldPage.g.hpp
                ${_tessera_codegen_base_fixture_dir}/demo/Form.g.hpp
                ${_tessera_codegen_base_fixture_dir}/demo/FormPage.g.hpp
                ${_tessera_codegen_base_fixture_dir}/scaffold_sample/Sample.g.hpp
                ${_tessera_codegen_base_fixture_dir}/scaffold_sample/Sample.hpp
                ${_tessera_codegen_base_fixture_dir}/scaffold_sample/Sample.cpp)
            add_custom_command(
                OUTPUT ${_tessera_codegen_base_fixture_headers}
                COMMAND codegen_base_emit_fixtures ${_tessera_codegen_base_fixture_dir}
                DEPENDS codegen_base_emit_fixtures
                COMMENT "Generating ADR-040 base headers of the shared fixtures"
                VERBATIM)
            add_library(codegen_base_fixtures_compile OBJECT
                ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures/dynamic.cpp
                ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures/dvirt.cpp
                ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures/vlist.cpp
                ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures/vicon.cpp
                ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures/compose.cpp
                ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures/forms.cpp
                # The scaffold() stubs of the sample module: they must compile unedited.
                ${_tessera_codegen_base_fixture_dir}/scaffold_sample/Sample.cpp
                ${_tessera_codegen_base_fixture_headers})
            target_include_directories(codegen_base_fixtures_compile PRIVATE
                # Generated parents include their children's developer headers (`#include "Card.hpp"`).
                ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures
                ${_tessera_codegen_base_fixture_dir}/dynamic
                ${_tessera_codegen_base_fixture_dir}/dvirt
                ${_tessera_codegen_base_fixture_dir}/vlist
                ${_tessera_codegen_base_fixture_dir}/vicon
                ${_tessera_codegen_base_fixture_dir}/compose
                ${_tessera_codegen_base_fixture_dir}/demo
                ${_tessera_codegen_base_fixture_dir}/scaffold_sample)
            target_link_libraries(codegen_base_fixtures_compile PRIVATE
                tessera_scene tessera_virtual tessera_layout tessera_text_edit tessera_animation
                tessera_forms)
            target_compile_features(codegen_base_fixtures_compile PRIVATE cxx_std_23)
        endif ()
        add_test(NAME codegen_base_private_field_fails
            COMMAND ${CMAKE_COMMAND} --build ${PROJECT_BINARY_DIR} --config $<CONFIG>
                    --target codegen_base_private_field)
        set_tests_properties(codegen_base_private_field_fails PROPERTIES
            PASS_REGULAR_EXPRESSION "state_count_.*private|private.*state_count_"
            RESOURCE_LOCK tessera_codegen_negative_build)
        add_test(NAME codegen_base_wrong_signature_fails
            COMMAND ${CMAKE_COMMAND} --build ${PROJECT_BINARY_DIR} --config $<CONFIG>
                    --target codegen_base_wrong_signature)
        set_tests_properties(codegen_base_wrong_signature_fails PROPERTIES
            PASS_REGULAR_EXPRESSION "TESSERA_CG_MISSING_BINDING: component .Sample. needs .void on_click"
            RESOURCE_LOCK tessera_codegen_negative_build)

        # ADR-050 section 3.1 (AF5, issue #177): the resolve-cost gate. A developer class derives
        # from `services/Inbox.g.hpp`, `mount(context)` resolves each requirement once, and 1000
        # accessor reads inside a FrameScope add ZERO lookups -- asserted with AF1's audit counters
        # and paired with value checks, so a no-op accessor cannot satisfy it. The wall-clock
        # numbers behind the same path are the documented measurement in
        # docs/design/service-resolve-benchmark.md (tools/poc/service_resolve), not a second harness.
        if (EXISTS ${_tessera_codegen_golden_dir}/services/Inbox.g.hpp AND
            TARGET tessera_appfw_core)
            add_executable(codegen_services_runtime_tests
                ${PROJECT_SOURCE_DIR}/tests/unit/codegen_services_runtime_tests.cpp
                ${_tessera_codegen_base_dev_dir}/services/Inbox.cpp)
            target_include_directories(codegen_services_runtime_tests PRIVATE
                ${_tessera_codegen_golden_dir}/services
                ${_tessera_codegen_base_dev_dir}/services)
            target_link_libraries(codegen_services_runtime_tests PRIVATE
                tessera_scene tessera_appfw_core)
            target_compile_features(codegen_services_runtime_tests PRIVATE cxx_std_23)
            add_test(NAME codegen_services_runtime COMMAND codegen_services_runtime_tests)

            # Issue #177, the TSX half: the same contract driven from a TSX click handler. The build
            # compiles `nav.push("/compose")` through the real front end (analysed against a services
            # manifest) into `Inbox.g.hpp`, and the test compiles that header against a hand-written
            # `demo::Navigator` and clicks. The generator tool runs on the HOST, so a cross-compiling
            # build skips it like the other generated fixtures.
            if (NOT CMAKE_CROSSCOMPILING)
                add_executable(codegen_services_tsx_emit
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_services_tsx_emit.cpp)
                target_link_libraries(codegen_services_tsx_emit PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir tessera_services_types)
                set(_tessera_services_tsx_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_services_tsx)
                add_custom_command(
                    OUTPUT ${_tessera_services_tsx_dir}/Inbox.g.hpp
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_services_tsx_dir}
                    COMMAND codegen_services_tsx_emit ${_tessera_services_tsx_dir}
                    DEPENDS codegen_services_tsx_emit
                    VERBATIM)
                add_executable(codegen_services_tsx_runtime_tests
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_services_tsx_runtime_tests.cpp
                    ${_tessera_services_tsx_dir}/Inbox.g.hpp)
                target_include_directories(codegen_services_tsx_runtime_tests PRIVATE
                    ${_tessera_services_tsx_dir}
                    ${_tessera_codegen_base_dev_dir}/services_tsx
                    ${_tessera_codegen_base_dev_dir}/services)
                target_link_libraries(codegen_services_tsx_runtime_tests PRIVATE
                    tessera_scene tessera_appfw_core)
                target_compile_features(codegen_services_tsx_runtime_tests PRIVATE cxx_std_23)
                add_test(NAME codegen_services_tsx_runtime
                    COMMAND codegen_services_tsx_runtime_tests)

                # ADR-104 (issue #1526): a component whose effects call `setInterval` / `setTimeout` is
                # compiled through the real front end into `Ticker.g.hpp`, then mounted against a
                # `TimerHost` on a `ManualClock`.
                add_executable(codegen_timers_tsx_emit
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_timers_tsx_emit.cpp)
                target_link_libraries(codegen_timers_tsx_emit PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir)
                set(_tessera_timers_tsx_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_timers_tsx)
                add_custom_command(
                    OUTPUT ${_tessera_timers_tsx_dir}/Ticker.g.hpp
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_timers_tsx_dir}
                    COMMAND codegen_timers_tsx_emit ${_tessera_timers_tsx_dir}
                    DEPENDS codegen_timers_tsx_emit
                    VERBATIM)
                add_executable(codegen_timers_tsx_runtime_tests
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_timers_tsx_runtime_tests.cpp
                    ${_tessera_timers_tsx_dir}/Ticker.g.hpp)
                target_include_directories(codegen_timers_tsx_runtime_tests PRIVATE
                    ${_tessera_timers_tsx_dir}
                    ${_tessera_codegen_base_dev_dir}/timers_tsx)
                target_link_libraries(codegen_timers_tsx_runtime_tests PRIVATE
                    tessera_scene tessera_appfw_core)
                target_compile_features(codegen_timers_tsx_runtime_tests PRIVATE cxx_std_23)
                add_test(NAME codegen_timers_tsx_runtime COMMAND codegen_timers_tsx_runtime_tests)

                # Issue #1611: the library `Timer` and `Timestamp` tick through `useNow`; they are
                # compiled from packages/tessera-ui (with what Timestamp imports) into generated
                # bases and scaffolded developer classes, then mounted against a `TimerHost` on a
                # `ManualClock`.
                add_executable(codegen_clock_tsx_emit
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_clock_tsx_emit.cpp)
                target_link_libraries(codegen_clock_tsx_emit PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir)
                set(_tessera_clock_tsx_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_clock_tsx)
                set(_tessera_clock_tsx_ui ${PROJECT_SOURCE_DIR}/packages/tessera-ui)
                add_custom_command(
                    OUTPUT ${_tessera_clock_tsx_dir}/Timer.g.hpp ${_tessera_clock_tsx_dir}/Timer.hpp
                           ${_tessera_clock_tsx_dir}/Timestamp.g.hpp
                           ${_tessera_clock_tsx_dir}/Timestamp.hpp
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_clock_tsx_dir}
                    COMMAND codegen_clock_tsx_emit ${_tessera_clock_tsx_ui} ${_tessera_clock_tsx_dir}
                    DEPENDS codegen_clock_tsx_emit ${_tessera_clock_tsx_ui}/Timer.tsx
                            ${_tessera_clock_tsx_ui}/Timestamp.tsx ${_tessera_clock_tsx_ui}/HoverCard.tsx
                            ${_tessera_clock_tsx_ui}/CopyButton.tsx ${_tessera_clock_tsx_ui}/Icon.tsx
                            ${_tessera_clock_tsx_ui}/icons/IconGlyph.tsx
                    VERBATIM)
                add_executable(codegen_clock_tsx_runtime_tests
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_clock_tsx_runtime_tests.cpp
                    ${_tessera_clock_tsx_dir}/Timer.hpp ${_tessera_clock_tsx_dir}/Timestamp.hpp)
                target_include_directories(codegen_clock_tsx_runtime_tests PRIVATE
                    ${_tessera_clock_tsx_dir})
                target_link_libraries(codegen_clock_tsx_runtime_tests PRIVATE
                    tessera_scene tessera_appfw_core tessera_virtual)
                target_compile_features(codegen_clock_tsx_runtime_tests PRIVATE cxx_std_23)
                add_test(NAME codegen_clock_tsx_runtime COMMAND codegen_clock_tsx_runtime_tests)

                # ADR-111: a component with a `for...of` handler loop, array spread and Set state is
                # compiled through the real front end into `Picker.g.hpp`, then built and clicked.
                add_executable(codegen_handler_lang_emit
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_handler_lang_emit.cpp)
                target_link_libraries(codegen_handler_lang_emit PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir)
                set(_tessera_handler_lang_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_handler_lang)
                add_custom_command(
                    OUTPUT ${_tessera_handler_lang_dir}/Picker.g.hpp
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_handler_lang_dir}
                    COMMAND codegen_handler_lang_emit ${_tessera_handler_lang_dir}
                    DEPENDS codegen_handler_lang_emit
                    VERBATIM)
                add_executable(codegen_handler_lang_runtime_tests
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_handler_lang_runtime_tests.cpp
                    ${_tessera_handler_lang_dir}/Picker.g.hpp)
                target_include_directories(codegen_handler_lang_runtime_tests PRIVATE
                    ${_tessera_handler_lang_dir}
                    ${_tessera_codegen_base_dev_dir}/handler_lang)
                target_link_libraries(codegen_handler_lang_runtime_tests PRIVATE
                    tessera_scene tessera_appfw_core)
                target_compile_features(codegen_handler_lang_runtime_tests PRIVATE cxx_std_23)
                add_test(NAME codegen_handler_lang_runtime COMMAND codegen_handler_lang_runtime_tests)

                # ADR-111 item 4: `Record<string, int>` and `Map<string, string>` state compiled
                # through the real front end into `Board.g.hpp`, then built and clicked.
                add_executable(codegen_map_state_emit
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_map_state_emit.cpp)
                target_link_libraries(codegen_map_state_emit PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir)
                set(_tessera_map_state_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_map_state)
                add_custom_command(
                    OUTPUT ${_tessera_map_state_dir}/Board.g.hpp
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_map_state_dir}
                    COMMAND codegen_map_state_emit ${_tessera_map_state_dir}
                    DEPENDS codegen_map_state_emit $<TARGET_FILE:codegen_map_state_emit>
                    VERBATIM)
                add_executable(codegen_map_state_runtime_tests
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_map_state_runtime_tests.cpp
                    ${_tessera_map_state_dir}/Board.g.hpp)
                target_include_directories(codegen_map_state_runtime_tests PRIVATE
                    ${_tessera_map_state_dir}
                    ${_tessera_codegen_base_dev_dir}/map_state)
                target_link_libraries(codegen_map_state_runtime_tests PRIVATE
                    tessera_scene tessera_appfw_core)
                target_compile_features(codegen_map_state_runtime_tests PRIVATE cxx_std_23)
                add_test(NAME codegen_map_state_runtime COMMAND codegen_map_state_runtime_tests)

                # ADR-104 decision 2 (issue #1524): a component with a `useAsyncEffect` is compiled through
                # the real front end into `Sequence.g.hpp`, then mounted against an `AsyncEffectHost` over
                # a `TaskScope`, a `ManualClock` and a `TimerQueue`.
                add_executable(codegen_async_tsx_emit
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_async_tsx_emit.cpp)
                target_link_libraries(codegen_async_tsx_emit PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir)
                set(_tessera_async_tsx_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_async_tsx)
                add_custom_command(
                    OUTPUT ${_tessera_async_tsx_dir}/Sequence.g.hpp
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_async_tsx_dir}
                    COMMAND codegen_async_tsx_emit ${_tessera_async_tsx_dir}
                    DEPENDS codegen_async_tsx_emit
                    VERBATIM)
                add_executable(codegen_async_tsx_runtime_tests
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_async_tsx_runtime_tests.cpp
                    ${_tessera_async_tsx_dir}/Sequence.g.hpp)
                target_include_directories(codegen_async_tsx_runtime_tests PRIVATE
                    ${_tessera_async_tsx_dir}
                    ${_tessera_codegen_base_dev_dir}/async_tsx)
                target_link_libraries(codegen_async_tsx_runtime_tests PRIVATE
                    tessera_scene tessera_appfw_core)
                target_compile_features(codegen_async_tsx_runtime_tests PRIVATE cxx_std_23)
                add_test(NAME codegen_async_tsx_runtime COMMAND codegen_async_tsx_runtime_tests)

                # P18: the Canvas intrinsic end to end - a `<Canvas id label onClick>` page is
                # compiled through the real front end into `CanvasPage.g.hpp`, built, and a
                # canvas::CanvasSurface is registered into the generated box by id.
                add_executable(codegen_canvas_tsx_emit
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_canvas_tsx_emit.cpp)
                target_link_libraries(codegen_canvas_tsx_emit PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir)
                set(_tessera_canvas_tsx_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_canvas_tsx)
                add_custom_command(
                    OUTPUT ${_tessera_canvas_tsx_dir}/CanvasPage.g.hpp
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_canvas_tsx_dir}
                    COMMAND codegen_canvas_tsx_emit ${_tessera_canvas_tsx_dir}
                    DEPENDS codegen_canvas_tsx_emit
                    VERBATIM)
                add_executable(codegen_canvas_tsx_runtime_tests
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_canvas_tsx_runtime_tests.cpp
                    ${_tessera_canvas_tsx_dir}/CanvasPage.g.hpp)
                target_include_directories(codegen_canvas_tsx_runtime_tests PRIVATE
                    ${_tessera_canvas_tsx_dir}
                    ${_tessera_codegen_base_dev_dir}/canvas_tsx
                    ${PROJECT_SOURCE_DIR}/tests/unit)
                target_link_libraries(codegen_canvas_tsx_runtime_tests PRIVATE
                    tessera_canvas tessera_paint tessera_scene tessera_runtime)
                target_compile_features(codegen_canvas_tsx_runtime_tests PRIVATE cxx_std_23)
                add_test(NAME codegen_canvas_tsx_runtime COMMAND codegen_canvas_tsx_runtime_tests)

                # Issue #1524: the emitter for the async-service-await component pair; the runtime test
                # that drives it over a TestApp lives in tests/unit/CMakeLists.txt (a shipping target
                # may not link tessera_testing, issue #454).
                add_executable(codegen_async_service_tsx_emit
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_async_service_tsx_emit.cpp)
                target_link_libraries(codegen_async_service_tsx_emit PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir tessera_services_types)
                # ADR-124: the emitter for the promise-chain and async-handler components; the runtime
                # test lives in tests/unit/CMakeLists.txt for the same reason.
                add_executable(codegen_async_chain_tsx_emit
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_async_chain_tsx_emit.cpp)
                target_link_libraries(codegen_async_chain_tsx_emit PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir tessera_services_types)
                # ADR-124 slice 6: the emitter for the `Promise.all/race/allSettled` components.
                add_executable(codegen_async_join_tsx_emit
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_async_join_tsx_emit.cpp)
                target_link_libraries(codegen_async_join_tsx_emit PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir tessera_services_types)
                # ADR-050 open question 6, `useObservable` from TSX: a component that reads two service
                # observables in render is compiled through the real front end into `Header.g.hpp`,
                # then driven against a hand-written `demo::Navigator` that owns the observables.
                add_executable(codegen_observable_tsx_emit
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_observable_tsx_emit.cpp)
                target_link_libraries(codegen_observable_tsx_emit PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir tessera_services_types)
                set(_tessera_observable_tsx_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_observable_tsx)
                add_custom_command(
                    OUTPUT ${_tessera_observable_tsx_dir}/Header.g.hpp
                        ${_tessera_observable_tsx_dir}/demo_types.hpp
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_observable_tsx_dir}
                    COMMAND codegen_observable_tsx_emit ${_tessera_observable_tsx_dir}
                    DEPENDS codegen_observable_tsx_emit
                    VERBATIM)
                add_executable(codegen_observable_tsx_runtime_tests
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_observable_tsx_runtime_tests.cpp
                    ${_tessera_observable_tsx_dir}/Header.g.hpp
                    ${_tessera_observable_tsx_dir}/demo_types.hpp)
                target_include_directories(codegen_observable_tsx_runtime_tests PRIVATE
                    ${_tessera_observable_tsx_dir}
                    ${_tessera_codegen_base_dev_dir}/observable_tsx)
                target_link_libraries(codegen_observable_tsx_runtime_tests PRIVATE
                    tessera_scene tessera_appfw_core tessera_appfw_i18n tessera_virtual)
                target_compile_features(codegen_observable_tsx_runtime_tests PRIVATE cxx_std_23)
                add_test(NAME codegen_observable_tsx_runtime
                    COMMAND codegen_observable_tsx_runtime_tests)

                # ADR-114, the live connection from TSX: a component that reads the built-in LiveHub and
                # one that reads an app-declared typed topic are compiled through the real front end into
                # `Orders.g.hpp` and `Feed.g.hpp`, then driven under TestApp over a real LiveService on
                # a FakeLiveTransport.
                add_executable(codegen_live_tsx_emit
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_live_tsx_emit.cpp)
                target_link_libraries(codegen_live_tsx_emit PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir tessera_services_types)
                set(_tessera_live_tsx_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_live_tsx)
                add_custom_command(
                    OUTPUT ${_tessera_live_tsx_dir}/Orders.g.hpp
                        ${_tessera_live_tsx_dir}/Feed.g.hpp
                        ${_tessera_live_tsx_dir}/LiveFeedPage.g.hpp
                        ${_tessera_live_tsx_dir}/demo_types.hpp
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_live_tsx_dir}
                    COMMAND codegen_live_tsx_emit ${_tessera_live_tsx_dir}
                        ${PROJECT_SOURCE_DIR}/samples/live-feed/LiveFeedPage.tsx
                    DEPENDS codegen_live_tsx_emit ${PROJECT_SOURCE_DIR}/samples/live-feed/LiveFeedPage.tsx
                    VERBATIM)
                add_executable(codegen_live_tsx_runtime_tests
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_live_tsx_runtime_tests.cpp
                    ${_tessera_live_tsx_dir}/Orders.g.hpp
                    ${_tessera_live_tsx_dir}/Feed.g.hpp
                    ${_tessera_live_tsx_dir}/LiveFeedPage.g.hpp
                    ${_tessera_live_tsx_dir}/demo_types.hpp)
                target_include_directories(codegen_live_tsx_runtime_tests PRIVATE
                    ${_tessera_live_tsx_dir}
                    ${_tessera_codegen_base_dev_dir}/live_tsx)
                target_link_libraries(codegen_live_tsx_runtime_tests PRIVATE
                    tessera_scene tessera_appfw_core tessera_appfw_live tessera_virtual)
                # It also links the test-only kit (`tessera_testing`); that link lives in
                # tests/unit/CMakeLists.txt, because this file is a shipping CMakeLists (testing_isolated).
                target_compile_features(codegen_live_tsx_runtime_tests PRIVATE cxx_std_23)
                add_test(NAME codegen_live_tsx_runtime
                    COMMAND codegen_live_tsx_runtime_tests)

                # #1102, a zustand-shim store from TSX: the store's service class and a component that
                # reads and drives it are compiled through the real front end into `CartStore.store.hpp`
                # and `Badge.g.hpp`, then driven against a real UpdateScheduler.
                add_executable(codegen_store_tsx_emit
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_store_tsx_emit.cpp)
                target_link_libraries(codegen_store_tsx_emit PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir tessera_services_types)
                set(_tessera_store_tsx_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_store_tsx)
                add_custom_command(
                    OUTPUT ${_tessera_store_tsx_dir}/Badge.g.hpp
                        ${_tessera_store_tsx_dir}/CartStore.store.hpp
                        ${_tessera_store_tsx_dir}/demo_types.hpp
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_store_tsx_dir}
                    COMMAND codegen_store_tsx_emit ${_tessera_store_tsx_dir}
                    DEPENDS codegen_store_tsx_emit
                    VERBATIM)
                add_executable(codegen_store_tsx_runtime_tests
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_store_tsx_runtime_tests.cpp
                    ${_tessera_store_tsx_dir}/Badge.g.hpp
                    ${_tessera_store_tsx_dir}/CartStore.store.hpp
                    ${_tessera_store_tsx_dir}/demo_types.hpp)
                target_include_directories(codegen_store_tsx_runtime_tests PRIVATE
                    ${_tessera_store_tsx_dir}
                    ${_tessera_codegen_base_dev_dir}/store_tsx)
                target_link_libraries(codegen_store_tsx_runtime_tests PRIVATE
                    tessera_scene tessera_appfw_core)
                target_compile_features(codegen_store_tsx_runtime_tests PRIVATE cxx_std_23)
                add_test(NAME codegen_store_tsx_runtime
                    COMMAND codegen_store_tsx_runtime_tests)

                # #1118, the react-router shim from TSX: Routes with nested and index Route, Outlet,
                # NavLink, useLocation and useParams compiled through the real front end into
                # `Shell.g.hpp`/`Frame.g.hpp`, then driven over a real NavRouterService.
                add_executable(codegen_router_shim_emit
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_router_shim_emit.cpp)
                target_link_libraries(codegen_router_shim_emit PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir tessera_services_types)
                set(_tessera_router_shim_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_router_shim)
                add_custom_command(
                    OUTPUT ${_tessera_router_shim_dir}/Shell.g.hpp
                        ${_tessera_router_shim_dir}/Frame.g.hpp
                        ${_tessera_router_shim_dir}/Detail.g.hpp
                        ${_tessera_router_shim_dir}/Plain.g.hpp
                        ${_tessera_router_shim_dir}/Guard.g.hpp
                        ${_tessera_router_shim_dir}/Redirect.g.hpp
                        ${_tessera_router_shim_dir}/Dual.g.hpp
                        ${_tessera_router_shim_dir}/Filters.g.hpp
                        ${_tessera_router_shim_dir}/Paged.g.hpp
                        ${_tessera_router_shim_dir}/TesseraNavigateReplace.g.hpp
                        ${_tessera_router_shim_dir}/Wrapper.g.hpp
                        ${_tessera_router_shim_dir}/DetailLabel.g.hpp
                        ${_tessera_router_shim_dir}/DeepWrapper.g.hpp
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_router_shim_dir}
                    COMMAND codegen_router_shim_emit ${_tessera_router_shim_dir}
                    DEPENDS codegen_router_shim_emit
                    VERBATIM)
                add_executable(codegen_router_shim_runtime_tests
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_router_shim_runtime_tests.cpp
                    ${_tessera_router_shim_dir}/Shell.g.hpp
                    ${_tessera_router_shim_dir}/Frame.g.hpp
                    ${_tessera_router_shim_dir}/Detail.g.hpp
                    ${_tessera_router_shim_dir}/Plain.g.hpp
                    ${_tessera_router_shim_dir}/Guard.g.hpp
                    ${_tessera_router_shim_dir}/Redirect.g.hpp
                    ${_tessera_router_shim_dir}/Dual.g.hpp
                    ${_tessera_router_shim_dir}/Filters.g.hpp
                    ${_tessera_router_shim_dir}/Paged.g.hpp
                    ${_tessera_router_shim_dir}/TesseraNavigateReplace.g.hpp
                    ${_tessera_router_shim_dir}/Wrapper.g.hpp
                    ${_tessera_router_shim_dir}/DetailLabel.g.hpp
                    ${_tessera_router_shim_dir}/DeepWrapper.g.hpp)
                target_include_directories(codegen_router_shim_runtime_tests PRIVATE
                    ${_tessera_router_shim_dir}
                    ${_tessera_codegen_base_dev_dir}/router_shim)
                target_link_libraries(codegen_router_shim_runtime_tests PRIVATE
                    tessera_scene tessera_appfw_core tessera_appfw_navigation)
                target_compile_features(codegen_router_shim_runtime_tests PRIVATE cxx_std_23)
                add_test(NAME codegen_router_shim_runtime
                    COMMAND codegen_router_shim_runtime_tests)

                # #1046, `t()` from TSX: a component that reads three messages through the
                # `react-i18next` shim is compiled through the real front end into `Greeter.g.hpp`,
                # then driven against a real `LocaleService` whose language the test switches.
                add_executable(codegen_i18n_tsx_emit
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_i18n_tsx_emit.cpp)
                target_link_libraries(codegen_i18n_tsx_emit PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir tessera_services_types)
                set(_tessera_i18n_tsx_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_i18n_tsx)
                add_custom_command(
                    OUTPUT ${_tessera_i18n_tsx_dir}/Greeter.g.hpp
                        ${_tessera_i18n_tsx_dir}/Labelled.g.hpp
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_i18n_tsx_dir}
                    COMMAND codegen_i18n_tsx_emit ${_tessera_i18n_tsx_dir}
                    DEPENDS codegen_i18n_tsx_emit
                    VERBATIM)
                add_executable(codegen_i18n_tsx_runtime_tests
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_i18n_tsx_runtime_tests.cpp
                    ${_tessera_i18n_tsx_dir}/Greeter.g.hpp
                    ${_tessera_i18n_tsx_dir}/Labelled.g.hpp)
                target_include_directories(codegen_i18n_tsx_runtime_tests PRIVATE
                    ${_tessera_i18n_tsx_dir}
                    ${_tessera_codegen_base_dev_dir}/i18n_tsx)
                target_link_libraries(codegen_i18n_tsx_runtime_tests PRIVATE
                    tessera_scene tessera_appfw_core tessera_appfw_i18n)
                target_compile_features(codegen_i18n_tsx_runtime_tests PRIVATE cxx_std_23)
                add_test(NAME codegen_i18n_tsx_runtime
                    COMMAND codegen_i18n_tsx_runtime_tests)

                # ADR-081, the declarative <Overlay> from TSX: a component with an open state, an anchor
                # ref and onDismiss compiled through the real front end into `Menu.g.hpp`, then
                # driven over a real OverlayHost through the built-in OverlayService.
                add_executable(codegen_overlay_emit
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_overlay_emit.cpp)
                target_link_libraries(codegen_overlay_emit PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir tessera_services_types)
                set(_tessera_overlay_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_overlay)
                add_custom_command(
                    OUTPUT ${_tessera_overlay_dir}/Menu.g.hpp
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_overlay_dir}
                    COMMAND codegen_overlay_emit ${_tessera_overlay_dir}
                    DEPENDS codegen_overlay_emit
                    VERBATIM)
                add_executable(codegen_overlay_runtime_tests
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_overlay_runtime_tests.cpp
                    ${_tessera_overlay_dir}/Menu.g.hpp)
                target_include_directories(codegen_overlay_runtime_tests PRIVATE
                    ${_tessera_overlay_dir}
                    ${_tessera_codegen_base_dev_dir}/overlay)
                target_link_libraries(codegen_overlay_runtime_tests PRIVATE
                    tessera_scene tessera_appfw_core)
                target_compile_features(codegen_overlay_runtime_tests PRIVATE cxx_std_23)
                add_test(NAME codegen_overlay_runtime
                    COMMAND codegen_overlay_runtime_tests)
                # The committed golden is the emitted base: refresh it by copying the generated
                # file over tests/golden/codegen/overlay/Menu.g.hpp after reviewing the diff.
                add_test(NAME codegen_overlay_golden
                    COMMAND ${CMAKE_COMMAND} -E compare_files
                        ${_tessera_overlay_dir}/Menu.g.hpp
                        ${PROJECT_SOURCE_DIR}/tests/golden/codegen/overlay/Menu.g.hpp)

                # #656, pending UI from TSX: `useResource`, `Suspense`, `useTransition` and
                # `useDeferredValue` compiled through the real front end into `Feed.g.hpp`, then
                # driven next to the IR evaluator over one resource double.
                add_executable(codegen_pending_tsx_emit
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_pending_tsx_emit.cpp)
                target_include_directories(codegen_pending_tsx_emit PRIVATE
                    ${PROJECT_SOURCE_DIR}/tests/unit)
                target_link_libraries(codegen_pending_tsx_emit PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir tessera_ir_ids tessera_services_types)
                set(_tessera_pending_tsx_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_pending_tsx)
                add_custom_command(
                    OUTPUT ${_tessera_pending_tsx_dir}/Feed.g.hpp
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_pending_tsx_dir}
                    COMMAND codegen_pending_tsx_emit ${_tessera_pending_tsx_dir}
                    DEPENDS codegen_pending_tsx_emit
                    VERBATIM)
                add_executable(codegen_pending_tsx_tests
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_pending_tsx_tests.cpp
                    ${_tessera_pending_tsx_dir}/Feed.g.hpp)
                target_include_directories(codegen_pending_tsx_tests PRIVATE
                    ${_tessera_pending_tsx_dir}
                    ${_tessera_codegen_base_dev_dir}/pending_tsx
                    ${_tessera_codegen_base_dev_dir}/services
                    ${PROJECT_SOURCE_DIR}/tests/unit)
                target_link_libraries(codegen_pending_tsx_tests PRIVATE
                    tessera_scene tessera_appfw_core tessera_ir_eval tessera_lowering
                    tessera_jsx_frontend tessera_react_rules tessera_ir tessera_ir_ids
                    tessera_services_types)
                target_compile_features(codegen_pending_tsx_tests PRIVATE cxx_std_23)
                add_test(NAME codegen_pending_tsx COMMAND codegen_pending_tsx_tests)

                # #1525 (ADR-108): `useResource` over a list of records, a record and an optional
                # record, compiled through the real front end into `Inbox.g.hpp` and driven over
                # `FakeResource` doubles that publish typed values.
                add_executable(codegen_resource_data_tsx_emit
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_resource_data_tsx_emit.cpp)
                target_link_libraries(codegen_resource_data_tsx_emit PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir tessera_services_types)
                set(_tessera_resource_data_tsx_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_resource_data_tsx)
                add_custom_command(
                    OUTPUT ${_tessera_resource_data_tsx_dir}/Inbox.g.hpp
                        ${_tessera_resource_data_tsx_dir}/resdata_types.hpp
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_resource_data_tsx_dir}
                    COMMAND codegen_resource_data_tsx_emit ${_tessera_resource_data_tsx_dir}
                    DEPENDS codegen_resource_data_tsx_emit
                    VERBATIM)
                add_executable(codegen_resource_data_tsx_tests
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_resource_data_tsx_tests.cpp
                    ${_tessera_resource_data_tsx_dir}/Inbox.g.hpp
                    ${_tessera_resource_data_tsx_dir}/resdata_types.hpp)
                target_include_directories(codegen_resource_data_tsx_tests PRIVATE
                    ${_tessera_resource_data_tsx_dir}
                    ${_tessera_codegen_base_dev_dir}/resource_data_tsx
                    ${_tessera_codegen_base_dev_dir}/services)
                target_link_libraries(codegen_resource_data_tsx_tests PRIVATE
                    tessera_scene tessera_appfw_core tessera_virtual)
                target_compile_features(codegen_resource_data_tsx_tests PRIVATE cxx_std_23)
                add_test(NAME codegen_resource_data_tsx COMMAND codegen_resource_data_tsx_tests)

                # #1525 (ADR-115): `useMutation` compiled through the real front end into
                # `EditForm.g.hpp` and driven over a fake `MutationProvider` service.
                add_executable(codegen_mutation_tsx_emit
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_mutation_tsx_emit.cpp)
                target_link_libraries(codegen_mutation_tsx_emit PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir tessera_services_types)
                set(_tessera_mutation_tsx_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_mutation_tsx)
                add_custom_command(
                    OUTPUT ${_tessera_mutation_tsx_dir}/EditForm.g.hpp
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_mutation_tsx_dir}
                    COMMAND codegen_mutation_tsx_emit ${_tessera_mutation_tsx_dir}
                    DEPENDS codegen_mutation_tsx_emit
                    VERBATIM)
                add_executable(codegen_mutation_tsx_tests
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_mutation_tsx_tests.cpp
                    ${_tessera_mutation_tsx_dir}/EditForm.g.hpp)
                target_include_directories(codegen_mutation_tsx_tests PRIVATE
                    ${_tessera_mutation_tsx_dir}
                    ${_tessera_codegen_base_dev_dir}/mutation_tsx
                    ${_tessera_codegen_base_dev_dir}/services)
                target_link_libraries(codegen_mutation_tsx_tests PRIVATE
                    tessera_scene tessera_appfw_core)
                target_compile_features(codegen_mutation_tsx_tests PRIVATE cxx_std_23)
                add_test(NAME codegen_mutation_tsx COMMAND codegen_mutation_tsx_tests)

                # #1055: a `useState` whose initializer reads a prop starts at the caller's value
                # in the generated C++, through a generated parent.
                add_executable(codegen_state_init_emit
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_state_init_emit.cpp)
                target_include_directories(codegen_state_init_emit PRIVATE
                    ${PROJECT_SOURCE_DIR}/tests/unit)
                target_link_libraries(codegen_state_init_emit PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir tessera_ir_ids)
                set(_tessera_state_init_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_state_init)
                add_custom_command(
                    OUTPUT ${_tessera_state_init_dir}/Counter.g.hpp
                           ${_tessera_state_init_dir}/Host.g.hpp
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_state_init_dir}
                    COMMAND codegen_state_init_emit ${_tessera_state_init_dir}
                    DEPENDS codegen_state_init_emit
                    VERBATIM)
                add_executable(codegen_state_init_tests
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_state_init_tests.cpp
                    ${_tessera_state_init_dir}/Counter.g.hpp
                    ${_tessera_state_init_dir}/Host.g.hpp)
                target_include_directories(codegen_state_init_tests PRIVATE
                    ${_tessera_state_init_dir}
                    ${_tessera_codegen_base_dev_dir}/state_init)
                target_link_libraries(codegen_state_init_tests PRIVATE tessera_scene)
                target_compile_features(codegen_state_init_tests PRIVATE cxx_std_23)
                add_test(NAME codegen_state_init COMMAND codegen_state_init_tests)

                # #1069: scalar callback props (`(value: int) => void`) end to end through a
                # generated parent.
                add_executable(codegen_scalar_callback_emit
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_scalar_callback_emit.cpp)
                target_include_directories(codegen_scalar_callback_emit PRIVATE
                    ${PROJECT_SOURCE_DIR}/tests/unit)
                target_link_libraries(codegen_scalar_callback_emit PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir tessera_ir_ids)
                set(_tessera_scalar_callback_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_scalar_callback)
                add_custom_command(
                    OUTPUT ${_tessera_scalar_callback_dir}/Stepper.g.hpp
                           ${_tessera_scalar_callback_dir}/Host.g.hpp
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_scalar_callback_dir}
                    COMMAND codegen_scalar_callback_emit ${_tessera_scalar_callback_dir}
                    DEPENDS codegen_scalar_callback_emit
                    VERBATIM)
                add_executable(codegen_scalar_callback_tests
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_scalar_callback_tests.cpp
                    ${_tessera_scalar_callback_dir}/Stepper.g.hpp
                    ${_tessera_scalar_callback_dir}/Host.g.hpp)
                target_include_directories(codegen_scalar_callback_tests PRIVATE
                    ${_tessera_scalar_callback_dir}
                    ${_tessera_codegen_base_dev_dir}/scalar_callback)
                target_link_libraries(codegen_scalar_callback_tests PRIVATE tessera_scene)
                target_compile_features(codegen_scalar_callback_tests PRIVATE cxx_std_23)
                add_test(NAME codegen_scalar_callback COMMAND codegen_scalar_callback_tests)

                # #1728: event-typed callback props (`(e: PointerEvent) => void`) end to end
                # through a generated parent.
                add_executable(codegen_event_callback_emit
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_event_callback_emit.cpp)
                target_include_directories(codegen_event_callback_emit PRIVATE
                    ${PROJECT_SOURCE_DIR}/tests/unit)
                target_link_libraries(codegen_event_callback_emit PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir tessera_ir_ids)
                set(_tessera_event_callback_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_event_callback)
                add_custom_command(
                    OUTPUT ${_tessera_event_callback_dir}/Pad.g.hpp
                           ${_tessera_event_callback_dir}/Host.g.hpp
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_event_callback_dir}
                    COMMAND codegen_event_callback_emit ${_tessera_event_callback_dir}
                    DEPENDS codegen_event_callback_emit
                    VERBATIM)
                add_executable(codegen_event_callback_tests
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_event_callback_tests.cpp
                    ${_tessera_event_callback_dir}/Pad.g.hpp
                    ${_tessera_event_callback_dir}/Host.g.hpp)
                target_include_directories(codegen_event_callback_tests PRIVATE
                    ${_tessera_event_callback_dir}
                    ${_tessera_codegen_base_dev_dir}/event_callback)
                target_link_libraries(codegen_event_callback_tests PRIVATE tessera_scene)
                target_compile_features(codegen_event_callback_tests PRIVATE cxx_std_23)
                add_test(NAME codegen_event_callback COMMAND codegen_event_callback_tests)

                # #1178: a behavior callback arrow typed from the manifest payload (`useHotkeys`
                # `onTrigger: (chord) => ...`), TSX -> IR -> generated base -> a fired chord.
                add_executable(codegen_behavior_payload_emit
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_behavior_payload_emit.cpp)
                target_include_directories(codegen_behavior_payload_emit PRIVATE
                    ${PROJECT_SOURCE_DIR}/tests/unit)
                target_link_libraries(codegen_behavior_payload_emit PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir tessera_ir_ids)
                set(_tessera_behavior_payload_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_behavior_payload)
                add_custom_command(
                    OUTPUT ${_tessera_behavior_payload_dir}/Chords.g.hpp
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_behavior_payload_dir}
                    COMMAND codegen_behavior_payload_emit ${_tessera_behavior_payload_dir}
                    DEPENDS codegen_behavior_payload_emit
                    VERBATIM)
                add_executable(codegen_behavior_payload_tests
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_behavior_payload_tests.cpp
                    ${_tessera_behavior_payload_dir}/Chords.g.hpp)
                target_include_directories(codegen_behavior_payload_tests PRIVATE
                    ${_tessera_behavior_payload_dir}
                    ${_tessera_codegen_base_dev_dir}/behavior_payload)
                target_link_libraries(codegen_behavior_payload_tests PRIVATE
                    tessera_scene tessera_behavior)
                target_compile_features(codegen_behavior_payload_tests PRIVATE cxx_std_23)
                add_test(NAME codegen_behavior_payload COMMAND codegen_behavior_payload_tests)

                # #1196: a callback prop of a per-item instance whose handler reads the loop item
                # and index, end to end through a generated parent.
                add_executable(codegen_list_callback_emit
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_list_callback_emit.cpp)
                target_include_directories(codegen_list_callback_emit PRIVATE
                    ${PROJECT_SOURCE_DIR}/tests/unit)
                target_link_libraries(codegen_list_callback_emit PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir tessera_ir_ids)
                set(_tessera_list_callback_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_list_callback)
                add_custom_command(
                    OUTPUT ${_tessera_list_callback_dir}/Picker.g.hpp
                           ${_tessera_list_callback_dir}/Host.g.hpp
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_list_callback_dir}
                    COMMAND codegen_list_callback_emit ${_tessera_list_callback_dir}
                    DEPENDS codegen_list_callback_emit
                    VERBATIM)
                add_executable(codegen_list_callback_tests
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_list_callback_tests.cpp
                    ${_tessera_list_callback_dir}/Picker.g.hpp
                    ${_tessera_list_callback_dir}/Host.g.hpp)
                target_include_directories(codegen_list_callback_tests PRIVATE
                    ${_tessera_list_callback_dir}
                    ${_tessera_codegen_base_dev_dir}/list_callback)
                # A generated list may be windowed (ADR-087 amendment 1), which uses the virtual geometry.
                target_link_libraries(codegen_list_callback_tests PRIVATE tessera_scene tessera_virtual)
                target_compile_features(codegen_list_callback_tests PRIVATE cxx_std_23)
                add_test(NAME codegen_list_callback COMMAND codegen_list_callback_tests)

                # #1239: a callback prop reading a loop record generates (field-hashed rebind).
                add_executable(codegen_list_record_callback_tests
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_list_record_callback_tests.cpp)
                target_include_directories(codegen_list_record_callback_tests PRIVATE
                    ${PROJECT_SOURCE_DIR}/tests/unit)
                target_link_libraries(codegen_list_record_callback_tests PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir tessera_ir_ids)
                target_compile_features(codegen_list_record_callback_tests PRIVATE cxx_std_23)
                add_test(NAME codegen_list_record_callback
                    COMMAND codegen_list_record_callback_tests)

                # #1199: a scene `onClick` on a list-template node whose handler reads the loop
                # item and index, end to end through a generated parent.
                add_executable(codegen_list_scene_event_emit
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_list_scene_event_emit.cpp)
                target_include_directories(codegen_list_scene_event_emit PRIVATE
                    ${PROJECT_SOURCE_DIR}/tests/unit)
                target_link_libraries(codegen_list_scene_event_emit PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir tessera_ir_ids)
                set(_tessera_list_scene_event_dir
                    ${CMAKE_CURRENT_BINARY_DIR}/codegen_list_scene_event)
                # The codegen-level test compiles the fixture itself; the runtime test links the
                # generated header.
                add_executable(codegen_list_scene_event_emit_tests
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_list_scene_event_emit_tests.cpp)
                target_include_directories(codegen_list_scene_event_emit_tests PRIVATE
                    ${PROJECT_SOURCE_DIR}/tests/unit)
                target_link_libraries(codegen_list_scene_event_emit_tests PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir tessera_ir_ids)
                target_compile_features(codegen_list_scene_event_emit_tests PRIVATE cxx_std_23)
                add_test(NAME codegen_list_scene_event_emit
                    COMMAND codegen_list_scene_event_emit_tests)
                add_custom_command(
                    OUTPUT ${_tessera_list_scene_event_dir}/Host.g.hpp
                    COMMAND ${CMAKE_COMMAND} -E make_directory
                            ${_tessera_list_scene_event_dir}
                    COMMAND codegen_list_scene_event_emit ${_tessera_list_scene_event_dir}
                    DEPENDS codegen_list_scene_event_emit
                    VERBATIM)
                add_executable(codegen_list_scene_event_tests
                    ${PROJECT_SOURCE_DIR}/tests/unit/codegen_list_scene_event_tests.cpp
                    ${_tessera_list_scene_event_dir}/Host.g.hpp)
                target_include_directories(codegen_list_scene_event_tests PRIVATE
                    ${_tessera_list_scene_event_dir}
                    ${_tessera_codegen_base_dev_dir}/list_scene_event)
                target_link_libraries(codegen_list_scene_event_tests PRIVATE
                    tessera_scene tessera_virtual)
                target_compile_features(codegen_list_scene_event_tests PRIVATE cxx_std_23)
                add_test(NAME codegen_list_scene_event COMMAND codegen_list_scene_event_tests)

                # #1067/#1069: the real library Range, controlled and uncontrolled, through a
                # generated parent.
                add_executable(library_range_controlled_emit
                    ${PROJECT_SOURCE_DIR}/tests/unit/library_range_controlled_emit.cpp)
                target_include_directories(library_range_controlled_emit PRIVATE
                    ${PROJECT_SOURCE_DIR}/tests/unit)
                target_link_libraries(library_range_controlled_emit PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir tessera_ir_ids)
                set(_tessera_range_controlled_dir ${CMAKE_CURRENT_BINARY_DIR}/library_range_controlled)
                add_custom_command(
                    OUTPUT ${_tessera_range_controlled_dir}/Range.g.hpp
                           ${_tessera_range_controlled_dir}/Slider.g.hpp
                           ${_tessera_range_controlled_dir}/Host.g.hpp
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_range_controlled_dir}
                    COMMAND library_range_controlled_emit ${_tessera_range_controlled_dir}
                            ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Range.tsx
                            ${PROJECT_SOURCE_DIR}/packages/tessera-ui/primitives/Slider.tsx
                    DEPENDS library_range_controlled_emit
                            ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Range.tsx
                            ${PROJECT_SOURCE_DIR}/packages/tessera-ui/primitives/Slider.tsx
                    VERBATIM)
                add_executable(library_range_controlled_tests
                    ${PROJECT_SOURCE_DIR}/tests/unit/library_range_controlled_tests.cpp
                    ${_tessera_range_controlled_dir}/Range.g.hpp
                    ${_tessera_range_controlled_dir}/Slider.g.hpp
                    ${_tessera_range_controlled_dir}/Host.g.hpp)
                target_include_directories(library_range_controlled_tests PRIVATE
                    ${_tessera_range_controlled_dir}
                    ${_tessera_codegen_base_dev_dir}/range_controlled)
                target_link_libraries(library_range_controlled_tests PRIVATE tessera_scene tessera_layout)
                target_compile_features(library_range_controlled_tests PRIVATE cxx_std_23)
                add_test(NAME library_range_controlled COMMAND library_range_controlled_tests)

                # #1048: the real library Switch and Checkbox, controlled and uncontrolled, through
                # a generated parent.
                add_executable(library_toggle_uncontrolled_emit
                    ${PROJECT_SOURCE_DIR}/tests/unit/library_toggle_uncontrolled_emit.cpp)
                target_include_directories(library_toggle_uncontrolled_emit PRIVATE
                    ${PROJECT_SOURCE_DIR}/tests/unit)
                target_link_libraries(library_toggle_uncontrolled_emit PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir tessera_ir_ids)
                set(_tessera_toggle_dir ${CMAKE_CURRENT_BINARY_DIR}/library_toggle_uncontrolled)
                set(_tessera_toggle_srcs
                    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Switch.tsx
                    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Checkbox.tsx
                    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Icon.tsx
                    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/icons/IconGlyph.tsx)
                set(_tessera_toggle_gen
                    ${_tessera_toggle_dir}/Switch.g.hpp
                    ${_tessera_toggle_dir}/Checkbox.g.hpp
                    ${_tessera_toggle_dir}/Icon.g.hpp
                    ${_tessera_toggle_dir}/IconGlyph.g.hpp
                    ${_tessera_toggle_dir}/Host.g.hpp)
                add_custom_command(
                    OUTPUT ${_tessera_toggle_gen}
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_toggle_dir}
                    COMMAND library_toggle_uncontrolled_emit ${_tessera_toggle_dir}
                            ${_tessera_toggle_srcs}
                    DEPENDS library_toggle_uncontrolled_emit ${_tessera_toggle_srcs}
                    VERBATIM)
                add_executable(library_toggle_uncontrolled_tests
                    ${PROJECT_SOURCE_DIR}/tests/unit/library_toggle_uncontrolled_tests.cpp
                    ${_tessera_toggle_gen})
                target_include_directories(library_toggle_uncontrolled_tests PRIVATE
                    ${_tessera_toggle_dir}
                    ${_tessera_codegen_base_dev_dir}/toggle_uncontrolled)
                target_link_libraries(library_toggle_uncontrolled_tests PRIVATE
                    tessera_scene tessera_layout)
                target_compile_features(library_toggle_uncontrolled_tests PRIVATE cxx_std_23)
                add_test(NAME library_toggle_uncontrolled COMMAND library_toggle_uncontrolled_tests)

                # The library Thumbnail's frame states (loading/empty/uploading/removable) through
                # a generated parent, the headless half of PR1.
                add_executable(library_thumbnail_emit
                    ${PROJECT_SOURCE_DIR}/tests/unit/library_thumbnail_emit.cpp)
                target_include_directories(library_thumbnail_emit PRIVATE
                    ${PROJECT_SOURCE_DIR}/tests/unit)
                target_link_libraries(library_thumbnail_emit PRIVATE
                    tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules
                    tessera_ir tessera_ir_ids)
                set(_tessera_thumbnail_dir ${CMAKE_CURRENT_BINARY_DIR}/library_thumbnail_states)
                set(_tessera_thumbnail_srcs
                    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Thumbnail.tsx
                    ${PROJECT_SOURCE_DIR}/packages/tessera-ui/Skeleton.tsx)
                set(_tessera_thumbnail_gen
                    ${_tessera_thumbnail_dir}/Thumbnail.g.hpp
                    ${_tessera_thumbnail_dir}/Skeleton.g.hpp
                    ${_tessera_thumbnail_dir}/Host.g.hpp)
                add_custom_command(
                    OUTPUT ${_tessera_thumbnail_gen}
                    COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_thumbnail_dir}
                    COMMAND library_thumbnail_emit ${_tessera_thumbnail_dir}
                            ${_tessera_thumbnail_srcs}
                    DEPENDS library_thumbnail_emit ${_tessera_thumbnail_srcs}
                    VERBATIM)
                add_executable(library_thumbnail_states_tests
                    ${PROJECT_SOURCE_DIR}/tests/unit/library_thumbnail_states_tests.cpp
                    ${_tessera_thumbnail_gen})
                target_include_directories(library_thumbnail_states_tests PRIVATE
                    ${_tessera_thumbnail_dir}
                    ${_tessera_codegen_base_dev_dir}/thumbnail_states)
                target_link_libraries(library_thumbnail_states_tests PRIVATE
                    tessera_scene tessera_layout tessera_paint)
                target_compile_features(library_thumbnail_states_tests PRIVATE cxx_std_23)
                add_test(NAME library_thumbnail_states COMMAND library_thumbnail_states_tests)
            endif ()

            # Compile-fail checks, the same shape as the codegen_base_* cases and taking the same
            # resource lock: both drive the shared build directory.
            #
            #   service_undeclared   `service<Settings>()` for a valid interface the component never
            #                        declared -> TESSERA_CG_SERVICE_UNDECLARED
            #   service_not_interface `service<NotAService>()` for a type with no kServiceId ->
            #                        TESSERA_CG_SERVICE_NOT_INTERFACE
            foreach (_variant IN ITEMS undeclared not_interface)
                add_library(codegen_base_service_${_variant} OBJECT EXCLUDE_FROM_ALL
                    ${_tessera_codegen_base_dev_dir}/services/${_variant}/instantiate.cpp)
                target_include_directories(codegen_base_service_${_variant} PRIVATE
                    ${_tessera_codegen_golden_dir}/services
                    ${_tessera_codegen_base_dev_dir}/services
                    ${_tessera_codegen_base_dev_dir}/services/${_variant})
                target_link_libraries(codegen_base_service_${_variant} PRIVATE
                    tessera_scene tessera_appfw_core)
                target_compile_features(codegen_base_service_${_variant} PRIVATE cxx_std_23)
            endforeach ()
            add_test(NAME codegen_base_service_undeclared_fails
                COMMAND ${CMAKE_COMMAND} --build ${PROJECT_BINARY_DIR} --config $<CONFIG>
                        --target codegen_base_service_undeclared)
            set_tests_properties(codegen_base_service_undeclared_fails PROPERTIES
                PASS_REGULAR_EXPRESSION
                    "TESSERA_CG_SERVICE_UNDECLARED: component .Inbox. needs a .useService.*declaration for this service type"
                RESOURCE_LOCK tessera_codegen_negative_build)
            add_test(NAME codegen_base_service_not_interface_fails
                COMMAND ${CMAKE_COMMAND} --build ${PROJECT_BINARY_DIR} --config $<CONFIG>
                        --target codegen_base_service_not_interface)
            set_tests_properties(codegen_base_service_not_interface_fails PROPERTIES
                PASS_REGULAR_EXPRESSION
                    "TESSERA_CG_SERVICE_NOT_INTERFACE: component .Inbox. can only resolve a service interface"
                RESOURCE_LOCK tessera_codegen_negative_build)
        endif ()
    endif ()

    # The canvas path's native half (issue #167): prepared scene, recorded command stream, the report
    # the page parses, and the tolerance policy the pixel gate uses. Registered here rather than in
    # tests/unit/CMakeLists.txt so this lane does not edit the shared registry while other lanes work
    # in it - the same pattern src/ui/paint and tests/gpu/backends already use.
    #
    # Two translation units make one ctest case: `scene_frame_tests.cpp` covers the frame path and
    # `scene_frame_text_tests.cpp` covers text with a font (issue #387). They are split for the source
    # size limit, share `scene_frame_test_support.hpp`, and are linked into one executable so the
    # `scene_frame` case still proves the whole path in one run.
    add_executable(scene_frame_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scene_frame_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/scene_frame_text_tests.cpp
        # The shared folder loader for the project-frame case (the units the CLIs link).
        ${PROJECT_SOURCE_DIR}/tools/codegen/project_load.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/project_config.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/project_identity.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/project_assets.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_catalog.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/package_version.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/scene_frame.cpp
        ${_tessera_preview_text_sources}
        ${PROJECT_SOURCE_DIR}/tools/codegen/canvas_report.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/css_diagnostics_report.cpp)
    target_link_libraries(scene_frame_tests PRIVATE tessera_scene_preview)
    target_link_libraries(scene_frame_tests PRIVATE tessera_appfw_core tessera_message_format tessera_harness)
    target_include_directories(scene_frame_tests
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen
                ${PROJECT_SOURCE_DIR}/tests/unit)
    # The shipped font's absolute path: the text cases read the very bytes the page fetches, and ctest
    # may run from any directory (the same reason `TESSERA_FONT_FIXTURE` is absolutized elsewhere).
    target_compile_definitions(scene_frame_tests PRIVATE
        TESSERA_PREVIEW_FONT_PATH="${PROJECT_SOURCE_DIR}/designer/web/public/fonts/IBMPlexSans-Latin.ttf")
    target_link_libraries(scene_frame_tests PRIVATE
        tessera_behavior
        tessera_automation_scene
        tessera_css_module
        tessera_forms
        tessera_golden
        tessera_gpu
        tessera_ir_eval
        tessera_text_edit
        tessera_ir_ids
        tessera_layout
        tessera_lowering
        tessera_paint
        tessera_rhi_null
        tessera_scene
        tessera_schema
        tessera_style)
    add_test(NAME scene_frame COMMAND scene_frame_tests)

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
    add_executable(scene_stylesheet_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scene_stylesheet_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/scene_stylesheet_module_tests.cpp)
    target_link_libraries(scene_stylesheet_tests PRIVATE tessera_scene_preview)
    target_link_libraries(scene_stylesheet_tests PRIVATE tessera_appfw_core tessera_message_format tessera_harness)
    target_include_directories(scene_stylesheet_tests
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_link_libraries(scene_stylesheet_tests PRIVATE
        tessera_behavior
        tessera_automation_scene
        tessera_css_module
        tessera_forms
        tessera_ir_eval
        tessera_text_edit
        tessera_ir_ids
        tessera_layout
        tessera_lowering
        tessera_scene
        tessera_style)
    add_test(NAME scene_stylesheet COMMAND scene_stylesheet_tests)

    # A whole project through `evaluate_project` (the studio's project preview): the entry's component,
    # only the files and stylesheets the entry reaches, import-graph sheet order, and an error that
    # names a file instead of a default one.
    add_executable(scene_project_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scene_project_tests.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/scene_evaluate.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/scene_messages.cpp
        # The Studio's staging unit, exercised for its package table below.
        ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_project_stage.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/diagnose.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/diagnostics_json.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/diagnostic_record.cpp)
    target_link_libraries(scene_project_tests PRIVATE tessera_message_format tessera_harness)
    target_include_directories(scene_project_tests
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_link_libraries(scene_project_tests PRIVATE
        tessera_ir_eval
        tessera_ir_ids
        tessera_lowering)
    add_test(NAME scene_project COMMAND scene_project_tests)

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
    add_executable(scene_dynamic_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scene_dynamic_tests.cpp)
    target_link_libraries(scene_dynamic_tests PRIVATE tessera_scene_preview)
    target_link_libraries(scene_dynamic_tests PRIVATE tessera_appfw_core tessera_message_format tessera_harness)
    target_include_directories(scene_dynamic_tests
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_link_libraries(scene_dynamic_tests PRIVATE
        tessera_behavior
        tessera_automation_scene
        tessera_css_module
        tessera_forms
        tessera_ir_eval
        tessera_text_edit
        tessera_ir_ids
        tessera_layout
        tessera_lowering
        tessera_scene
        tessera_style)
    add_test(NAME scene_dynamic COMMAND scene_dynamic_tests)

    # User component instances in the preview (issue #594): props, children splicing, per-instance
    # state and nested instances. Registered beside `scene_dynamic`, which it shares fixtures with.
    add_executable(scene_component_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scene_component_tests.cpp)
    target_link_libraries(scene_component_tests PRIVATE tessera_scene_preview)
    target_link_libraries(scene_component_tests PRIVATE tessera_appfw_core tessera_message_format tessera_harness)
    target_include_directories(scene_component_tests
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_compile_definitions(scene_component_tests PRIVATE
        TESSERA_REPO_ROOT="${PROJECT_SOURCE_DIR}")
    target_link_libraries(scene_component_tests PRIVATE
        tessera_behavior
        tessera_automation_scene
        tessera_css_module
        tessera_forms
        tessera_ir_eval
        tessera_text_edit
        tessera_ir_ids
        tessera_layout
        tessera_lowering
        tessera_scene
        tessera_style)
    add_test(NAME scene_component COMMAND scene_component_tests)

    # An expression `role` follows state in the preview (Item's `as`, FR6), split from
    # scene_component_tests by size; same fixtures and link surface.
    add_executable(scene_role_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scene_role_tests.cpp)
    target_link_libraries(scene_role_tests PRIVATE tessera_scene_preview)
    target_link_libraries(scene_role_tests PRIVATE tessera_appfw_core tessera_message_format tessera_harness)
    target_include_directories(scene_role_tests
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_compile_definitions(scene_role_tests PRIVATE
        TESSERA_REPO_ROOT="${PROJECT_SOURCE_DIR}")
    target_link_libraries(scene_role_tests PRIVATE
        tessera_behavior
        tessera_automation_scene
        tessera_css_module
        tessera_forms
        tessera_ir_eval
        tessera_text_edit
        tessera_ir_ids
        tessera_layout
        tessera_lowering
        tessera_scene
        tessera_style)
    add_test(NAME scene_role COMMAND scene_role_tests)

    # ADR-131: named and indexed slots and slot forwarding in the preview builder.
    add_executable(scene_slots_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scene_slots_tests.cpp)
    target_link_libraries(scene_slots_tests PRIVATE tessera_scene_preview)
    target_link_libraries(scene_slots_tests PRIVATE tessera_appfw_core tessera_message_format tessera_harness)
    target_include_directories(scene_slots_tests PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_link_libraries(scene_slots_tests PRIVATE
        tessera_behavior
        tessera_automation_scene
        tessera_css_module
        tessera_forms
        tessera_ir_eval
        tessera_text_edit
        tessera_ir_ids
        tessera_layout
        tessera_lowering
        tessera_scene
        tessera_style)
    add_test(NAME scene_slots COMMAND scene_slots_tests)

    # ADR-133: multi-root components in the preview builder.
    add_executable(scene_multi_root_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scene_multi_root_tests.cpp)
    target_link_libraries(scene_multi_root_tests PRIVATE tessera_scene_preview)
    target_link_libraries(scene_multi_root_tests PRIVATE tessera_appfw_core tessera_message_format tessera_harness)
    target_include_directories(scene_multi_root_tests PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_link_libraries(scene_multi_root_tests PRIVATE
        tessera_behavior
        tessera_automation_scene
        tessera_css_module
        tessera_forms
        tessera_ir_eval
        tessera_text_edit
        tessera_ir_ids
        tessera_layout
        tessera_lowering
        tessera_scene
        tessera_style)
    add_test(NAME scene_multi_root COMMAND scene_multi_root_tests)

    # Issue #1386: the Field family composes the multi-root FieldLabel and FieldStatus with unchanged
    # trees (preview over the package sources).
    add_executable(library_field_parts_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/library_field_parts_tests.cpp)
    target_link_libraries(library_field_parts_tests PRIVATE tessera_scene_preview)
    target_link_libraries(library_field_parts_tests PRIVATE tessera_appfw_core tessera_message_format tessera_harness)
    target_include_directories(library_field_parts_tests PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_compile_definitions(library_field_parts_tests PRIVATE
        TESSERA_LIBRARY_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui")
    target_link_libraries(library_field_parts_tests PRIVATE
        tessera_behavior
        tessera_automation_scene
        tessera_css_module
        tessera_forms
        tessera_ir_eval
        tessera_text_edit
        tessera_ir_ids
        tessera_layout
        tessera_lowering
        tessera_scene
        tessera_style)
    add_test(NAME library_field_parts COMMAND library_field_parts_tests)

    # The default-locale catalog in the designer's in-memory path (#1105, #1120): preview text from
    # the staged catalog and the key check in the diagnostics. Beside `scene_component`, whose
    # fixtures and project plumbing it reuses.
    add_executable(scene_catalog_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scene_catalog_tests.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/diagnose.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/diagnostics_json.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/diagnostic_record.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_project_stage.cpp)
    target_link_libraries(scene_catalog_tests PRIVATE tessera_scene_preview)
    target_link_libraries(scene_catalog_tests PRIVATE tessera_appfw_core tessera_message_format tessera_harness)
    target_include_directories(scene_catalog_tests
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(scene_catalog_tests PRIVATE
        tessera_behavior
        tessera_automation_scene
        tessera_codegen
        tessera_css_module
        tessera_forms
        tessera_ir_eval
        tessera_text_edit
        tessera_ir_ids
        tessera_layout
        tessera_lowering
        tessera_scene
        tessera_style)
    add_test(NAME scene_catalog COMMAND scene_catalog_tests)

    # A store imported from another file in the whole-project diagnostics (#1121, #1113): the walk
    # binds it before the importer's hooks are rewritten. Same plumbing as `scene_catalog`.
    add_executable(scene_store_import_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scene_store_import_tests.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/diagnose.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/diagnostics_json.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/diagnostic_record.cpp)
    target_link_libraries(scene_store_import_tests PRIVATE tessera_scene_preview)
    target_link_libraries(scene_store_import_tests PRIVATE tessera_appfw_core tessera_message_format tessera_harness)
    target_include_directories(scene_store_import_tests
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(scene_store_import_tests PRIVATE
        tessera_behavior
        tessera_automation_scene
        tessera_codegen
        tessera_css_module
        tessera_forms
        tessera_ir_eval
        tessera_text_edit
        tessera_ir_ids
        tessera_layout
        tessera_lowering
        tessera_scene
        tessera_style)
    add_test(NAME scene_store_import COMMAND scene_store_import_tests)

    # Behaviors in the preview (ADR-064 item 7, spike #658; behavior-hooks-v1.md section 10): the
    # session builds the same registry `Instance` the generated base does, attaches it to the node
    # the hook's `ref` resolved to, and drives it with the session's own normalized input. Registered
    # here rather than in tests/unit/CMakeLists.txt for the same reason `scene_dynamic` is.
    add_executable(scene_behavior_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scene_behavior_tests.cpp)
    target_link_libraries(scene_behavior_tests PRIVATE tessera_scene_preview)
    target_link_libraries(scene_behavior_tests PRIVATE tessera_appfw_core tessera_message_format tessera_harness)
    target_include_directories(scene_behavior_tests
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_link_libraries(scene_behavior_tests PRIVATE
        tessera_automation_scene
        tessera_behavior
        tessera_css_module
        tessera_forms
        tessera_ir_eval
        tessera_text_edit
        tessera_ir_ids
        tessera_layout
        tessera_lowering
        tessera_scene
        tessera_style)
    add_test(NAME scene_behavior COMMAND scene_behavior_tests)

    # The pending UI in the preview (issue #657, pending-ui-v1.md sections 10 and 11): a TSX
    # component with a suspending resource, previewed with the resource faked, shows the fallback,
    # the content and the pending state. Compiled through the real front end by the #656 fixture.
    add_executable(scene_pending_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scene_pending_tests.cpp)
    target_link_libraries(scene_pending_tests PRIVATE tessera_scene_preview)
    target_link_libraries(scene_pending_tests PRIVATE tessera_appfw_core tessera_message_format tessera_harness)
    target_include_directories(scene_pending_tests
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(scene_pending_tests PRIVATE
        tessera_automation_scene
        tessera_behavior
        tessera_css_module
        tessera_forms
        tessera_ir_eval
        tessera_ir_ids
        tessera_jsx_frontend
        tessera_layout
        tessera_lowering
        tessera_react_rules
        tessera_scene
        tessera_services_types
        tessera_style
        tessera_text_edit)
    add_test(NAME scene_pending COMMAND scene_pending_tests)

    # The declarative <Overlay> in the preview (ADR-081): its content is mounted inline under a
    # placeholder node. Compiled through the real front end by the #656 fixture's compile helper.
    add_executable(scene_overlay_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scene_overlay_tests.cpp)
    target_link_libraries(scene_overlay_tests PRIVATE tessera_scene_preview)
    target_link_libraries(scene_overlay_tests PRIVATE tessera_appfw_core tessera_message_format tessera_harness)
    target_include_directories(scene_overlay_tests
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(scene_overlay_tests PRIVATE
        tessera_automation_scene
        tessera_behavior
        tessera_css_module
        tessera_forms
        tessera_ir_eval
        tessera_ir_ids
        tessera_jsx_frontend
        tessera_layout
        tessera_lowering
        tessera_react_rules
        tessera_scene
        tessera_services_types
        tessera_style
        tessera_text_edit)
    add_test(NAME scene_overlay COMMAND scene_overlay_tests)

    # The studio's foldable preview (issue #408): a simulated `FoldInfo` reaches the same metrics and
    # safe-area path the app runs, a posture change is one layout pass, and the preview's SafeArea
    # box equals a real `AppHost`'s for the same snapshot. Registered here rather than in
    # tests/unit/CMakeLists.txt for the same reason `scene_frame` is.
    add_executable(scene_fold_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scene_fold_tests.cpp)
    target_link_libraries(scene_fold_tests PRIVATE tessera_scene_preview)
    target_link_libraries(scene_fold_tests PRIVATE tessera_appfw_core tessera_message_format tessera_harness)
    target_include_directories(scene_fold_tests
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_link_libraries(scene_fold_tests PRIVATE
        tessera_behavior
        tessera_app
        tessera_automation_scene
        tessera_css_module
        tessera_forms
        tessera_hal_metrics
        tessera_ir_eval
        tessera_text_edit
        tessera_ir_ids
        tessera_layout
        tessera_lowering
        tessera_scene
        tessera_runtime
        tessera_scene
        tessera_style)
    add_test(NAME scene_fold COMMAND scene_fold_tests)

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
    add_executable(scene_capture_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scene_capture_tests.cpp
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
        ${_tessera_preview_text_sources})
    target_link_libraries(scene_capture_tests PRIVATE tessera_canvas_session tessera_scene_preview)
    target_link_libraries(scene_capture_tests PRIVATE tessera_appfw_core tessera_message_format tessera_harness)
    target_include_directories(scene_capture_tests
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_link_libraries(scene_capture_tests PRIVATE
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
        tessera_runtime
        tessera_schema)
    add_test(NAME scene_capture COMMAND scene_capture_tests)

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
    add_executable(scene_viewport_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scene_viewport_tests.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/canvas_report.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/css_diagnostics_report.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/scene_frame.cpp
        ${_tessera_preview_text_sources})
    target_link_libraries(scene_viewport_tests PRIVATE tessera_canvas_session tessera_scene_preview)
    target_link_libraries(scene_viewport_tests PRIVATE tessera_appfw_core tessera_message_format tessera_harness)
    target_include_directories(scene_viewport_tests
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen
                ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(scene_viewport_tests PRIVATE
        tessera_behavior
        tessera_app
        tessera_automation_scene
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
    add_test(NAME scene_viewport COMMAND scene_viewport_tests)

    # `useReducedMotion()` in the preview (issue #1316): the canvas's hook, its own `@media` answer
    # and a real `AppHost`'s context all follow one flag, and the CSS evaluator agrees with them.
    add_executable(reduced_motion_parity_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/reduced_motion_parity_tests.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/canvas_report.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/css_diagnostics_report.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/scene_frame.cpp
        ${_tessera_preview_text_sources})
    target_link_libraries(reduced_motion_parity_tests PRIVATE tessera_canvas_session tessera_scene_preview)
    target_link_libraries(reduced_motion_parity_tests PRIVATE tessera_appfw_core tessera_message_format tessera_harness)
    target_include_directories(reduced_motion_parity_tests
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen
                ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(reduced_motion_parity_tests PRIVATE
        tessera_behavior
        tessera_app
        tessera_automation_scene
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
    add_test(NAME reduced_motion_parity COMMAND reduced_motion_parity_tests)

    # The canvas viewport limits (issue #690): the one clamp that keeps a typed size, a device
    # profile's DPR or a raw `viewport.set` from asking the canvas for a backing store the device
    # cannot create. Pure over three numbers, so it links no session, no device and no font: the
    # page's half of the same rule is `scripts/ci/preview_viewport_limits.mjs`.
    add_executable(canvas_viewport_limit_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/canvas_viewport_limit_tests.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/canvas_viewport_request.cpp)
    target_include_directories(canvas_viewport_limit_tests
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen
               ${PROJECT_SOURCE_DIR}/include)
    add_test(NAME canvas_viewport_limit COMMAND canvas_viewport_limit_tests)

    # The debug overlay document (issue #433): the hinge band and the safe areas the previewed tree
    # was laid out against. Pure over a `WindowMetrics`, so it links the HAL metric rules and nothing
    # else - no device, no session, no font.
    add_executable(canvas_overlay_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/canvas_overlay_tests.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/canvas_overlay_report.cpp)
    target_include_directories(canvas_overlay_tests
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_link_libraries(canvas_overlay_tests PRIVATE tessera_hal_metrics)
    add_test(NAME canvas_overlay COMMAND canvas_overlay_tests)

    # ADR-074 in the preview: the simulated posture answers `@media (device-posture)` and the
    # viewport-segment features through the host's `with_fold`, a document built at a posture has
    # its rules on the first build, and a posture change re-resolves the running tree once per
    # answer that flips.
    add_executable(scene_fold_media_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scene_fold_media_tests.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/canvas_report.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/css_diagnostics_report.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/scene_frame.cpp
        ${_tessera_preview_text_sources})
    target_link_libraries(scene_fold_media_tests PRIVATE tessera_canvas_session tessera_scene_preview)
    target_link_libraries(scene_fold_media_tests PRIVATE tessera_appfw_core tessera_message_format tessera_harness)
    target_include_directories(scene_fold_media_tests
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen
                ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(scene_fold_media_tests PRIVATE
        tessera_behavior
        tessera_app
        tessera_automation_scene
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
    add_test(NAME scene_fold_media COMMAND scene_fold_media_tests)

    # ADR-074 `env()` in the preview: the simulated device answers the standard variables through the
    # host's `window_environment`, and a change re-resolves the running tree only for a variable a
    # sheet reads.
    add_executable(scene_environment_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scene_environment_tests.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/canvas_report.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/css_diagnostics_report.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/scene_frame.cpp
        ${_tessera_preview_text_sources})
    target_link_libraries(scene_environment_tests PRIVATE tessera_canvas_session tessera_scene_preview)
    target_link_libraries(scene_environment_tests PRIVATE tessera_appfw_core tessera_message_format tessera_harness)
    target_include_directories(scene_environment_tests
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen
                ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(scene_environment_tests PRIVATE
        tessera_behavior
        tessera_app
        tessera_automation_scene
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
    add_test(NAME scene_environment COMMAND scene_environment_tests)

    # The skin's safe area reaching the engine's layout (issue #171's skins slice,
    # `designer-studio-v1.md` sections 5.1 and 5.2): non-zero insets pad a `SafeArea`'s content by
    # exactly what the skin declared, zero insets leave the frame unchanged, a skin change is one
    # layout pass with no stale padding, the cutout rectangle reaches the metrics, and the ABI
    # refuses a negative inset with `TESSERA_STUDIO_SKIN`. Registered here rather than in
    # tests/unit/CMakeLists.txt for the same reason `scene_fold` is: this lane does not edit the
    # shared registry while other lanes work in it.
    add_executable(scene_skin_geometry_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/scene_skin_geometry_tests.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/canvas_report.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/css_diagnostics_report.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/scene_frame.cpp
        # The ABI argument parsing, which is where the refusal lives. It is Emscripten-free and
        # WebGPU-free on purpose, so the rules are type-checked on the host lanes too.
        ${PROJECT_SOURCE_DIR}/tools/codegen/wasm_canvas_safe_area.cpp
        ${_tessera_preview_text_sources})
    target_link_libraries(scene_skin_geometry_tests PRIVATE tessera_canvas_session tessera_scene_preview)
    target_link_libraries(scene_skin_geometry_tests PRIVATE tessera_appfw_core tessera_message_format tessera_harness)
    target_include_directories(scene_skin_geometry_tests
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_link_libraries(scene_skin_geometry_tests PRIVATE
        tessera_behavior
        tessera_automation_scene
        tessera_css_module
        tessera_forms
        tessera_gpu
        tessera_hal_metrics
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
    add_test(NAME scene_skin_geometry COMMAND scene_skin_geometry_tests)

    add_executable(codegen_layering_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_layering_tests.cpp)

    target_link_libraries(codegen_layering_tests PRIVATE tessera_codegen)

    target_compile_definitions(codegen_layering_tests PRIVATE
        TESSERA_COMPILER_SOURCE_DIR="${PROJECT_SOURCE_DIR}/src/compiler")

    add_test(NAME codegen_layering COMMAND codegen_layering_tests)

    # Embedded stylesheet blobs (issue #81, ADR-048): the `_stylesheets.hpp` file codegen emits for a
    # module with blobs, the warning/error matrix, and the CLI path that compiles CSS and feeds them.
    # The CLI part needs subprocess execution and skips where the platform does not have it.
    add_executable(codegen_stylesheet_embed_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_stylesheet_embed_tests.cpp)

    target_link_libraries(codegen_stylesheet_embed_tests PRIVATE
        tessera_codegen
        tessera_style)

    if (CMAKE_SYSTEM_NAME MATCHES "^(iOS|tvOS|watchOS)$")
        target_compile_definitions(codegen_stylesheet_embed_tests PRIVATE TESSERA_NO_SUBPROCESS=1)
    endif ()

    add_test(NAME codegen_stylesheet_embed
        COMMAND codegen_stylesheet_embed_tests $<TARGET_FILE:tessera_codegen_cli>)

    add_executable(codegen_stylesheet_embed_cli_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_stylesheet_embed_cli_tests.cpp)
    target_include_directories(codegen_stylesheet_embed_cli_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)
    target_link_libraries(codegen_stylesheet_embed_cli_tests PRIVATE
        tessera_codegen
        tessera_style)
    if (CMAKE_SYSTEM_NAME MATCHES "^(iOS|tvOS|watchOS)$")
        target_compile_definitions(codegen_stylesheet_embed_cli_tests PRIVATE TESSERA_NO_SUBPROCESS=1)
    endif ()
    add_test(NAME codegen_stylesheet_embed_cli
        COMMAND codegen_stylesheet_embed_cli_tests $<TARGET_FILE:tessera_codegen_cli>)

    # `@import` inlined at build time through the project root and package roots (ADR-141 section
    # 1, issue #1804): the CLI embeds the inlined sheet and fails loudly on a bad import.
    add_executable(codegen_css_import_cli_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_css_import_cli_tests.cpp)
    target_include_directories(codegen_css_import_cli_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)
    target_link_libraries(codegen_css_import_cli_tests PRIVATE
        tessera_codegen
        tessera_style)
    if (CMAKE_SYSTEM_NAME MATCHES "^(iOS|tvOS|watchOS)$")
        target_compile_definitions(codegen_css_import_cli_tests PRIVATE TESSERA_NO_SUBPROCESS=1)
    endif ()
    add_test(NAME codegen_css_import_cli
        COMMAND codegen_css_import_cli_tests $<TARGET_FILE:tessera_codegen_cli>)

    # CSS module scoping of the embedded blob (issue #463): a `*.module.css` must compile into the
    # blob as its scoped rewrite, while a plain sheet in the same run keeps its authored bytes. Its
    # own executable because `codegen_stylesheet_embed_tests` is at the 500-line file size limit; the
    # test name keeps that prefix so `-R codegen_stylesheet_embed` runs both.
    add_executable(codegen_stylesheet_embed_module_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_stylesheet_embed_module_tests.cpp)

    target_link_libraries(codegen_stylesheet_embed_module_tests PRIVATE
        tessera_codegen
        tessera_style)

    if (CMAKE_SYSTEM_NAME MATCHES "^(iOS|tvOS|watchOS)$")
        target_compile_definitions(codegen_stylesheet_embed_module_tests PRIVATE TESSERA_NO_SUBPROCESS=1)
    endif ()

    add_test(NAME codegen_stylesheet_embed_module
        COMMAND codegen_stylesheet_embed_module_tests $<TARGET_FILE:tessera_codegen_cli>)

    # Embedded theme asset (issue #81, ADR-048): the `<module>_theme.hpp` file codegen emits, its
    # determinism, and the CLI path that parses `assets.theme` and fails with the typed code on a
    # broken asset. The CLI part needs subprocess execution.
    add_executable(codegen_theme_embed_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_theme_embed_tests.cpp)

    target_link_libraries(codegen_theme_embed_tests PRIVATE
        tessera_codegen
        tessera_style)

    if (CMAKE_SYSTEM_NAME MATCHES "^(iOS|tvOS|watchOS)$")
        target_compile_definitions(codegen_theme_embed_tests PRIVATE TESSERA_NO_SUBPROCESS=1)
    endif ()

    add_test(NAME codegen_theme_embed
        COMMAND codegen_theme_embed_tests $<TARGET_FILE:tessera_codegen_cli>)

    # `assets.fontPack` (#970): the CLI checks the theme's `fontPacks` pins against the manifest.
    add_executable(codegen_font_pack_embed_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_font_pack_embed_tests.cpp)
    target_include_directories(codegen_font_pack_embed_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)

    if (CMAKE_SYSTEM_NAME MATCHES "^(iOS|tvOS|watchOS)$")
        target_compile_definitions(codegen_font_pack_embed_tests PRIVATE TESSERA_NO_SUBPROCESS=1)
    endif ()

    add_test(NAME codegen_font_pack_embed
        COMMAND codegen_font_pack_embed_tests $<TARGET_FILE:tessera_codegen_cli>)

    # End-to-end proof: build the generated sample and inspect the attached metadata, children,
    # focusability and text through the real scene API (no GPU).
    add_executable(codegen_runtime_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_runtime_tests.cpp
        ${_tessera_codegen_base_dev_dir}/Sample.cpp)

    target_include_directories(codegen_runtime_tests PRIVATE
        ${_tessera_codegen_golden_dir} ${_tessera_codegen_base_dev_dir})
    target_link_libraries(codegen_runtime_tests PRIVATE
        tessera_scene
        tessera_text_edit
        tessera_animation
        tessera_style)
    target_compile_features(codegen_runtime_tests PRIVATE cxx_std_23)

    add_test(NAME codegen_runtime COMMAND codegen_runtime_tests)

    # Scheduled updates (issue #5): setters schedule, the flush runs update() once.
    add_executable(codegen_schedule_runtime_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_schedule_runtime_tests.cpp
        ${_tessera_codegen_base_dev_dir}/Sample.cpp)

    target_include_directories(codegen_schedule_runtime_tests PRIVATE
        ${_tessera_codegen_golden_dir} ${_tessera_codegen_base_dev_dir})
    target_link_libraries(codegen_schedule_runtime_tests PRIVATE
        tessera_scene
        tessera_text_edit
        tessera_animation
        tessera_runtime)
    target_compile_features(codegen_schedule_runtime_tests PRIVATE cxx_std_23)

    add_test(NAME codegen_schedule_runtime COMMAND codegen_schedule_runtime_tests)

    # Conditional + keyed-list codegen: goldens from hand-built IR (the `.tsx` front end cannot
    # author a list type yet) and a runtime test over the compiled generated component.
    add_executable(codegen_dynamic_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_dynamic_tests.cpp)

    target_link_libraries(codegen_dynamic_tests PRIVATE tessera_codegen)

    target_compile_definitions(codegen_dynamic_tests PRIVATE
        TESSERA_CODEGEN_GOLDEN_DIR="${_tessera_codegen_golden_dir}")

    add_test(NAME codegen_dynamic COMMAND codegen_dynamic_tests)

    # Issue #1252: a TextArea's `rows`/`wrap` reach the generated base, split from
    # `codegen_dynamic_tests` when that file reached the 500-line limit.
    add_executable(codegen_textarea_fields_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_textarea_fields_tests.cpp)

    target_link_libraries(codegen_textarea_fields_tests PRIVATE tessera_codegen)

    add_test(NAME codegen_textarea_fields COMMAND codegen_textarea_fields_tests)

    # Issue #1240: dynamic per-item element metadata (className/id/role/aria-*/inline style) in a
    # list template, split from `codegen_dynamic_tests` when that file neared the 500-line limit.
    add_executable(codegen_list_metadata_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_list_metadata_tests.cpp)

    target_link_libraries(codegen_list_metadata_tests PRIVATE tessera_codegen)

    add_test(NAME codegen_list_metadata COMMAND codegen_list_metadata_tests)

    # ADR-113 (#1534): dynamic custom properties in an inline `style` get distinct generated members.
    add_executable(codegen_custom_property_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_custom_property_tests.cpp)

    target_link_libraries(codegen_custom_property_tests PRIVATE tessera_codegen)

    add_test(NAME codegen_custom_property COMMAND codegen_custom_property_tests)

    # Issue #830: a derived (`listFilter`/`listSlice`) `.map` source, split from
    # `codegen_dynamic_tests` when that file reached the 500-line limit.
    add_executable(codegen_derived_source_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_derived_source_tests.cpp)

    target_link_libraries(codegen_derived_source_tests PRIVATE tessera_codegen)

    add_test(NAME codegen_derived_source COMMAND codegen_derived_source_tests)

    # ADR-067 spike #661 (off by default): a `Suspense` boundary and a transition-marked setter.
    # Goldens from hand-built IR (the `.tsx` front end cannot author either yet), plus a runtime test
    # over the compiled generated component and the differential test against the IR evaluator.
    add_executable(codegen_pending_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_pending_tests.cpp)

    target_link_libraries(codegen_pending_tests PRIVATE tessera_codegen)

    target_compile_definitions(codegen_pending_tests PRIVATE
        TESSERA_CODEGEN_GOLDEN_DIR="${_tessera_codegen_golden_dir}")

    add_test(NAME codegen_pending COMMAND codegen_pending_tests)

    # The developer class over the committed pending base: the boundary really swaps scene subtrees,
    # the old subtree survives a refresh, and a full transition cycle allocates nothing.
    if (EXISTS ${_tessera_codegen_golden_dir}/pending/Feed.g.hpp)
        add_executable(codegen_pending_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_pending_runtime_tests.cpp
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/pending/Feed.cpp)

        target_include_directories(codegen_pending_runtime_tests PRIVATE
            ${_tessera_codegen_golden_dir}/pending
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/pending)
        target_link_libraries(codegen_pending_runtime_tests PRIVATE tessera_scene)
        target_compile_features(codegen_pending_runtime_tests PRIVATE cxx_std_23)

        # Replaces the global operator new/delete to count allocations; see the helper's comment.
        tessera_allow_allocator_override(codegen_pending_runtime_tests)

        add_test(NAME codegen_pending_runtime COMMAND codegen_pending_runtime_tests)

        # The differential test: the IR evaluator and the generated component run one script of
        # pending-UI operations and must agree after every step (ADR-067 spike #661).
        add_executable(codegen_pending_parity_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_pending_parity_tests.cpp
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/pending/Feed.cpp)

        target_include_directories(codegen_pending_parity_tests PRIVATE
            ${_tessera_codegen_golden_dir}/pending
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/pending
            ${PROJECT_SOURCE_DIR}/tests/unit)
        target_link_libraries(codegen_pending_parity_tests PRIVATE
            tessera_scene tessera_ir_eval)
        target_compile_features(codegen_pending_parity_tests PRIVATE cxx_std_23)

        add_test(NAME codegen_pending_parity COMMAND codegen_pending_parity_tests)
    endif ()

    # #656: the resource-driven component (ResourceViews instead of the fake resource). It needs a
    # declared service, so it borrows the AF5 fixture's interface header and links the appfw core.
    if (EXISTS ${_tessera_codegen_golden_dir}/pending/ResourceFeed.g.hpp AND
        TARGET tessera_appfw_core)
        foreach (_resource_test IN ITEMS runtime parity)
            add_executable(codegen_pending_resource_${_resource_test}_tests
                ${PROJECT_SOURCE_DIR}/tests/unit/codegen_pending_resource_${_resource_test}_tests.cpp
                ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/pending/ResourceFeed.cpp)
            target_include_directories(codegen_pending_resource_${_resource_test}_tests PRIVATE
                ${_tessera_codegen_golden_dir}/pending
                ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/pending
                ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/services
                ${PROJECT_SOURCE_DIR}/tests/unit)
            target_compile_features(codegen_pending_resource_${_resource_test}_tests PRIVATE
                cxx_std_23)
            add_test(NAME codegen_pending_resource_${_resource_test}
                COMMAND codegen_pending_resource_${_resource_test}_tests)
        endforeach ()
        target_link_libraries(codegen_pending_resource_runtime_tests PRIVATE
            tessera_scene tessera_appfw_core tessera_runtime)
        tessera_allow_allocator_override(codegen_pending_resource_runtime_tests)
        target_link_libraries(codegen_pending_resource_parity_tests PRIVATE
            tessera_scene tessera_appfw_core tessera_ir_eval)
    endif ()

    # #656 follow-ups: typed data, `.error`, dirty tracking, provider binding and an effect over a
    # resource, on the compiled generated component (docs/specs/pending-ui-v1.md section 6).
    if (EXISTS ${_tessera_codegen_golden_dir}/pending/ProviderFeed.g.hpp AND
        TARGET tessera_appfw_core)
        add_executable(codegen_pending_provider_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_pending_provider_tests.cpp
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/pending/ProviderFeed.cpp)
        target_include_directories(codegen_pending_provider_tests PRIVATE
            ${_tessera_codegen_golden_dir}/pending
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/pending
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/services)
        target_link_libraries(codegen_pending_provider_tests PRIVATE
            tessera_scene tessera_appfw_core tessera_runtime)
        target_compile_features(codegen_pending_provider_tests PRIVATE cxx_std_23)
        tessera_allow_allocator_override(codegen_pending_provider_tests)
        add_test(NAME codegen_pending_provider COMMAND codegen_pending_provider_tests)
    endif ()

    # The developer class (tests/unit/codegen_base/fixtures/Dynamic.hpp) over the committed base.
    if (EXISTS ${_tessera_codegen_golden_dir}/Dynamic.g.hpp)
        add_executable(codegen_dynamic_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_dynamic_runtime_tests.cpp)

        target_include_directories(codegen_dynamic_runtime_tests PRIVATE
            ${_tessera_codegen_golden_dir}
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures)
        target_link_libraries(codegen_dynamic_runtime_tests PRIVATE tessera_scene)
        target_compile_features(codegen_dynamic_runtime_tests PRIVATE cxx_std_23)

        add_test(NAME codegen_dynamic_runtime COMMAND codegen_dynamic_runtime_tests)
    endif ()

    # A `.map` loop over a derived list source (issue #830): the cache recomputes only when the
    # predicate's input changes, insertion/removal keep identity, and a duplicate key reports once
    # and stays rendered. Compiles the hand-written `Filtered` developer class over the generated
    # base from the hand-built IR in codegen_dynamic_tests.
    if (EXISTS ${_tessera_codegen_golden_dir}/Filtered.g.hpp)
        add_executable(codegen_derived_source_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_derived_source_runtime_tests.cpp)

        target_include_directories(codegen_derived_source_runtime_tests PRIVATE
            ${_tessera_codegen_golden_dir}
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures)
        target_link_libraries(codegen_derived_source_runtime_tests PRIVATE tessera_scene)
        target_compile_features(codegen_derived_source_runtime_tests PRIVATE cxx_std_23)

        add_test(NAME codegen_derived_source_runtime
            COMMAND codegen_derived_source_runtime_tests)
    endif ()

    # Component composition and the static `children` slot: goldens from hand-built IR plus a
    # runtime test over the compiled generated components (a nested instance keeps its own state).
    add_executable(codegen_composition_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_composition_tests.cpp)

    target_link_libraries(codegen_composition_tests PRIVATE tessera_codegen)

    target_compile_definitions(codegen_composition_tests PRIVATE
        TESSERA_CODEGEN_GOLDEN_DIR="${_tessera_codegen_golden_dir}")

    add_test(NAME codegen_composition COMMAND codegen_composition_tests)

    # The developer classes (tests/unit/codegen_base/fixtures/{Card,CardPage}.hpp) over the committed
    # bases, generated from the hand-built IR in codegen_composition_tests.
    if (EXISTS ${_tessera_codegen_golden_dir}/CardPage.g.hpp AND EXISTS
        ${_tessera_codegen_golden_dir}/Card.g.hpp)
        add_executable(codegen_composition_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_composition_runtime_tests.cpp)

        target_include_directories(codegen_composition_runtime_tests PRIVATE
            ${_tessera_codegen_golden_dir}
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures)
        target_link_libraries(codegen_composition_runtime_tests PRIVATE tessera_scene)
        target_compile_features(codegen_composition_runtime_tests PRIVATE cxx_std_23)

        add_test(NAME codegen_composition_runtime COMMAND codegen_composition_runtime_tests)
    endif ()

    if (EXISTS ${_tessera_codegen_golden_dir}/ForwardWrap.g.hpp AND EXISTS ${_tessera_codegen_golden_dir}/ForwardOuter.g.hpp)
        # ADR-040 (#218): the developer classes (tests/unit/codegen_base/fixtures/Forward*.hpp) over
        # the committed bases, generated from the TSX in lowering_callback_forward_tests.
        add_executable(codegen_callback_forward_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_callback_forward_runtime_tests.cpp)

        target_include_directories(codegen_callback_forward_runtime_tests PRIVATE
            ${_tessera_codegen_golden_dir}
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures)
        target_link_libraries(codegen_callback_forward_runtime_tests PRIVATE
            tessera_scene
            tessera_text_edit
            tessera_animation
            tessera_style)
        target_compile_features(codegen_callback_forward_runtime_tests PRIVATE cxx_std_23)

        # Replaces the global operator new/delete to count allocations; see the helper's comment.
        tessera_allow_allocator_override(codegen_callback_forward_runtime_tests)

        add_test(NAME codegen_callback_forward_runtime
            COMMAND codegen_callback_forward_runtime_tests)
    endif ()

    add_executable(codegen_instances_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_instances_tests.cpp)

    target_link_libraries(codegen_instances_tests PRIVATE
        tessera_codegen
        tessera_ir)

    target_include_directories(codegen_instances_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)

    target_compile_definitions(codegen_instances_tests PRIVATE
        TESSERA_CODEGEN_INSTANCES_GOLDEN_DIR="${_tessera_codegen_instances_golden_dir}")

    add_test(NAME codegen_instances COMMAND codegen_instances_tests)

    # ADR-121 (#1563): the per-reason `TESSERA_LAZY_INELIGIBLE` matrix, split from
    # codegen_instances_tests at the file-size limit.
    add_executable(codegen_lazy_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_lazy_tests.cpp)

    target_link_libraries(codegen_lazy_tests PRIVATE
        tessera_codegen
        tessera_ir)

    target_include_directories(codegen_lazy_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)

    add_test(NAME codegen_lazy COMMAND codegen_lazy_tests)

    # Issue #1191: a list in a per-item instance's slot is retained per outer item.
    add_executable(codegen_peritem_slot_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_peritem_slot_tests.cpp)

    target_link_libraries(codegen_peritem_slot_tests PRIVATE
        tessera_codegen
        tessera_ir)

    target_include_directories(codegen_peritem_slot_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)

    add_test(NAME codegen_peritem_slot COMMAND codegen_peritem_slot_tests)

    # ADR-056 slice 2: the emitted dirty mask. The generator shape and golden of the `Probe`
    # fixture, then the per-binding behavior over the committed base.
    set(_tessera_codegen_mask_golden_dir ${_tessera_codegen_golden_dir}/mask)
    add_executable(codegen_mask_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_mask_tests.cpp)
    target_link_libraries(codegen_mask_tests PRIVATE tessera_codegen tessera_ir)
    target_include_directories(codegen_mask_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_compile_definitions(codegen_mask_tests PRIVATE
        TESSERA_CODEGEN_MASK_GOLDEN_DIR="${_tessera_codegen_mask_golden_dir}")
    add_test(NAME codegen_mask COMMAND codegen_mask_tests)

    if (EXISTS ${_tessera_codegen_mask_golden_dir}/Probe.g.hpp)
        add_executable(codegen_mask_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_mask_runtime_tests.cpp)
        target_include_directories(codegen_mask_runtime_tests PRIVATE
            ${_tessera_codegen_mask_golden_dir}
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures/mask)
        target_link_libraries(codegen_mask_runtime_tests PRIVATE tessera_scene)
        target_compile_features(codegen_mask_runtime_tests PRIVATE cxx_std_23)
        add_test(NAME codegen_mask_runtime COMMAND codegen_mask_runtime_tests)
    endif ()

    # ADR-131: named and indexed slots and slot forwarding, lowered from TSX
    # (tests/unit/slots_fixture.hpp). `codegen_slots_tests --write` owns tests/golden/codegen/slots.
    set(_tessera_codegen_slots_golden_dir ${_tessera_codegen_golden_dir}/slots)
    add_executable(codegen_slots_tests ${PROJECT_SOURCE_DIR}/tests/unit/codegen_slots_tests.cpp)
    target_link_libraries(codegen_slots_tests PRIVATE tessera_lowering tessera_codegen tessera_ir_ids)
    target_include_directories(codegen_slots_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_compile_definitions(codegen_slots_tests PRIVATE
        TESSERA_CODEGEN_SLOTS_GOLDEN_DIR="${_tessera_codegen_slots_golden_dir}")
    add_test(NAME codegen_slots COMMAND codegen_slots_tests)

    if (EXISTS ${_tessera_codegen_slots_golden_dir}/Page.g.hpp)
        add_executable(codegen_slots_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_slots_runtime_tests.cpp)
        target_include_directories(codegen_slots_runtime_tests PRIVATE
            ${_tessera_codegen_slots_golden_dir}
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures/slots)
        target_link_libraries(codegen_slots_runtime_tests PRIVATE tessera_scene)
        target_compile_features(codegen_slots_runtime_tests PRIVATE cxx_std_23)
        add_test(NAME codegen_slots_runtime COMMAND codegen_slots_runtime_tests)
    endif ()

    # Issue #1610, ADR-134: list indexing, record list prop arguments and an indexed slot's entry
    # count, lowered from TSX (tests/unit/list_index_fixture.hpp). `codegen_list_index_tests --write`
    # owns tests/golden/codegen/list_index.
    set(_tessera_codegen_list_index_golden_dir ${_tessera_codegen_golden_dir}/list_index)
    add_executable(codegen_list_index_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_list_index_tests.cpp)
    target_link_libraries(codegen_list_index_tests PRIVATE
        tessera_lowering tessera_codegen tessera_ir_ids)
    target_include_directories(codegen_list_index_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_compile_definitions(codegen_list_index_tests PRIVATE
        TESSERA_CODEGEN_LIST_INDEX_GOLDEN_DIR="${_tessera_codegen_list_index_golden_dir}")
    add_test(NAME codegen_list_index COMMAND codegen_list_index_tests)

    if (EXISTS ${_tessera_codegen_list_index_golden_dir}/Board.g.hpp)
        add_executable(codegen_list_index_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_list_index_runtime_tests.cpp)
        target_include_directories(codegen_list_index_runtime_tests PRIVATE
            ${_tessera_codegen_list_index_golden_dir}
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures/list_index)
        target_link_libraries(codegen_list_index_runtime_tests PRIVATE tessera_scene tessera_virtual)
        target_compile_features(codegen_list_index_runtime_tests PRIVATE cxx_std_23)
        add_test(NAME codegen_list_index_runtime COMMAND codegen_list_index_runtime_tests)
    endif ()

    # Issue #1533: the value forms of `.map`/`.reduce`, lowered from TSX
    # (tests/unit/list_map_fixture.hpp). `codegen_list_map_tests --write` owns
    # tests/golden/codegen/list_map.
    set(_tessera_codegen_list_map_golden_dir ${_tessera_codegen_golden_dir}/list_map)
    add_executable(codegen_list_map_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_list_map_tests.cpp)
    target_link_libraries(codegen_list_map_tests PRIVATE
        tessera_lowering tessera_codegen tessera_ir_ids)
    target_include_directories(codegen_list_map_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_compile_definitions(codegen_list_map_tests PRIVATE
        TESSERA_CODEGEN_LIST_MAP_GOLDEN_DIR="${_tessera_codegen_list_map_golden_dir}")
    add_test(NAME codegen_list_map COMMAND codegen_list_map_tests)

    if (EXISTS ${_tessera_codegen_list_map_golden_dir}/Board.g.hpp)
        add_executable(codegen_list_map_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_list_map_runtime_tests.cpp)
        target_include_directories(codegen_list_map_runtime_tests PRIVATE
            ${_tessera_codegen_list_map_golden_dir}
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures/list_map)
        target_link_libraries(codegen_list_map_runtime_tests PRIVATE tessera_scene tessera_virtual)
        target_compile_features(codegen_list_map_runtime_tests PRIVATE cxx_std_23)
        add_test(NAME codegen_list_map_runtime COMMAND codegen_list_map_runtime_tests)
    endif ()

    # ADR-133: multi-root components, lowered from TSX (tests/unit/multi_root_fixture.hpp).
    # `codegen_multi_root_tests --write` owns tests/golden/codegen/multi_root.
    set(_tessera_codegen_multi_root_golden_dir ${_tessera_codegen_golden_dir}/multi_root)
    add_executable(codegen_multi_root_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_multi_root_tests.cpp)
    target_link_libraries(codegen_multi_root_tests PRIVATE
        tessera_lowering tessera_codegen tessera_ir_ids)
    target_include_directories(codegen_multi_root_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_compile_definitions(codegen_multi_root_tests PRIVATE
        TESSERA_CODEGEN_MULTI_ROOT_GOLDEN_DIR="${_tessera_codegen_multi_root_golden_dir}")
    add_test(NAME codegen_multi_root COMMAND codegen_multi_root_tests)

    add_executable(codegen_multi_root_runtime_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_multi_root_runtime_tests.cpp)
    target_include_directories(codegen_multi_root_runtime_tests PRIVATE
        ${_tessera_codegen_multi_root_golden_dir}
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures/multi_root)
    target_link_libraries(codegen_multi_root_runtime_tests PRIVATE tessera_scene tessera_virtual)
    target_compile_features(codegen_multi_root_runtime_tests PRIVATE cxx_std_23)
    add_test(NAME codegen_multi_root_runtime COMMAND codegen_multi_root_runtime_tests)

    # ADR-087 amendment 1 (slice 4c): the generated shape of a windowed list and its behavior over
    # the committed golden. `codegen_windowed_tests --write` owns tests/golden/codegen/windowed.
    set(_tessera_codegen_windowed_golden_dir ${_tessera_codegen_golden_dir}/windowed)
    add_executable(codegen_windowed_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_windowed_tests.cpp)
    target_link_libraries(codegen_windowed_tests PRIVATE tessera_codegen tessera_ir)
    target_include_directories(codegen_windowed_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_compile_definitions(codegen_windowed_tests PRIVATE
        TESSERA_CODEGEN_WINDOWED_GOLDEN_DIR="${_tessera_codegen_windowed_golden_dir}")
    add_test(NAME codegen_windowed COMMAND codegen_windowed_tests)

    if (EXISTS ${_tessera_codegen_windowed_golden_dir}/Feed.g.hpp)
        add_executable(codegen_windowed_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_windowed_runtime_tests.cpp)
        target_include_directories(codegen_windowed_runtime_tests PRIVATE
            ${_tessera_codegen_windowed_golden_dir}
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures/windowed)
        target_link_libraries(codegen_windowed_runtime_tests PRIVATE tessera_scene tessera_virtual)
        target_compile_features(codegen_windowed_runtime_tests PRIVATE cxx_std_23)
        add_test(NAME codegen_windowed_runtime COMMAND codegen_windowed_runtime_tests)
    endif ()

    # ADR-056 slice 3: a parent schedules a child on a prop change instead of calling update().
    if (EXISTS ${_tessera_codegen_mask_golden_dir}/Top.g.hpp)
        add_executable(codegen_chain_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_chain_runtime_tests.cpp)
        target_include_directories(codegen_chain_runtime_tests PRIVATE
            ${_tessera_codegen_mask_golden_dir}
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures/chain)
        target_link_libraries(codegen_chain_runtime_tests PRIVATE tessera_scene)
        target_compile_features(codegen_chain_runtime_tests PRIVATE cxx_std_23)
        add_test(NAME codegen_chain_runtime COMMAND codegen_chain_runtime_tests)
    endif ()

    # ADR-040 (#218): the developer classes in tests/unit/codegen_base/fixtures/instances over the
    # committed bases, generated from the hand-built IR in codegen_instances_tests.
    if (EXISTS ${_tessera_codegen_instances_golden_dir}/Page.g.hpp AND EXISTS
        ${_tessera_codegen_instances_golden_dir}/Row.g.hpp)
        add_executable(codegen_instances_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_instances_runtime_tests.cpp)

        target_include_directories(codegen_instances_runtime_tests PRIVATE
            ${_tessera_codegen_instances_golden_dir}
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures/instances)
        target_link_libraries(codegen_instances_runtime_tests PRIVATE tessera_scene)
        target_compile_features(codegen_instances_runtime_tests PRIVATE cxx_std_23)

        add_test(NAME codegen_instances_runtime COMMAND codegen_instances_runtime_tests)

        # #1171/#1176: dynamic slot content over the committed Frame/Gate bases.
        add_executable(codegen_slot_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_slot_runtime_tests.cpp)

        target_include_directories(codegen_slot_runtime_tests PRIVATE
            ${_tessera_codegen_instances_golden_dir}
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures/instances)
        target_link_libraries(codegen_slot_runtime_tests PRIVATE tessera_scene)
        target_compile_features(codegen_slot_runtime_tests PRIVATE cxx_std_23)

        add_test(NAME codegen_slot_runtime COMMAND codegen_slot_runtime_tests)

        # #440: how many update() calls one state change costs. The same committed Page/Row bases
        # under a counting developer class for Row (fixtures/update_count).
        add_executable(codegen_update_fanout_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_update_fanout_tests.cpp)

        target_include_directories(codegen_update_fanout_tests PRIVATE
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures/update_count
            ${_tessera_codegen_instances_golden_dir})
        target_link_libraries(codegen_update_fanout_tests PRIVATE tessera_scene)
        target_compile_features(codegen_update_fanout_tests PRIVATE cxx_std_23)

        add_test(NAME codegen_update_fanout COMMAND codegen_update_fanout_tests)
    endif ()

    if (EXISTS ${_tessera_codegen_golden_dir}/Button.g.hpp AND EXISTS
        ${_tessera_codegen_golden_dir}/ButtonDemo.g.hpp)
        # ADR-040 (#218): the developer classes (tests/unit/codegen_base/fixtures/Button*.hpp) over
        # the committed bases, generated from packages/tessera-ui/Button.tsx by
        # library_button_lowering_tests.
        add_executable(library_button_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/library_button_runtime_tests.cpp)

        target_include_directories(library_button_runtime_tests PRIVATE
            ${_tessera_codegen_golden_dir}
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures)
        target_link_libraries(library_button_runtime_tests PRIVATE
            tessera_scene
            tessera_behavior
            tessera_text_edit
            tessera_animation
            tessera_style)
        target_compile_features(library_button_runtime_tests PRIVATE cxx_std_23)

        add_test(NAME library_button_runtime COMMAND library_button_runtime_tests)
    endif ()

    if (EXISTS ${_tessera_codegen_golden_dir}/scrollspy/ScrollSpy.g.hpp AND EXISTS
        ${_tessera_codegen_golden_dir}/scrollspy/ScrollSpyDemo.g.hpp)
        # Issue #1653: the developer classes (tests/unit/codegen_base/fixtures/{ScrollSpy,Outline,
        # OutlineItem,ScrollSpyDemo}.hpp) over the committed bases, generated from
        # packages/tessera-ui/ScrollSpy.tsx by library_scrollspy_lowering_tests.
        add_executable(library_scrollspy_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/library_scrollspy_runtime_tests.cpp)

        target_include_directories(library_scrollspy_runtime_tests PRIVATE
            ${_tessera_codegen_golden_dir}/scrollspy
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures)
        target_link_libraries(library_scrollspy_runtime_tests PRIVATE
            tessera_scene
            tessera_behavior
            tessera_animation
            tessera_style
            tessera_virtual)
        target_compile_features(library_scrollspy_runtime_tests PRIVATE cxx_std_23)

        add_test(NAME library_scrollspy_runtime COMMAND library_scrollspy_runtime_tests)
    endif ()

    if (EXISTS ${_tessera_codegen_golden_dir}/linechart/LineChart.g.hpp AND EXISTS
        ${_tessera_codegen_golden_dir}/linechart/LineChartDemo.g.hpp)
        # Issue #1706: the developer classes (tests/unit/codegen_base/fixtures/LineChartDemo.hpp)
        # over the committed bases, generated from packages/tessera-ui/{LineChart,AreaChart,
        # ChartAxisY,ChartGrid,BarChart}.tsx and the demo by library_line_chart_lowering_tests.
        add_executable(library_line_chart_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/library_line_chart_runtime_tests.cpp)

        target_include_directories(library_line_chart_runtime_tests PRIVATE
            ${_tessera_codegen_golden_dir}/linechart
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures)
        target_link_libraries(library_line_chart_runtime_tests PRIVATE
            tessera_scene
            tessera_behavior
            tessera_animation
            tessera_style)
        target_compile_features(library_line_chart_runtime_tests PRIVATE cxx_std_23)

        add_test(NAME library_line_chart_runtime COMMAND library_line_chart_runtime_tests)
    endif ()

    if (EXISTS ${_tessera_codegen_golden_dir}/pininput/PinInput.g.hpp AND EXISTS
        ${_tessera_codegen_golden_dir}/pininput/PinDemo.g.hpp)
        # ADR-040 (#218): the developer classes (tests/unit/codegen_base/fixtures/Pin*.hpp) over
        # the committed bases, generated from packages/tessera-ui/PinInput.tsx and the demo by
        # library_pininput_lowering_tests.
        add_executable(library_pininput_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/library_pininput_runtime_tests.cpp)

        target_include_directories(library_pininput_runtime_tests PRIVATE
            ${_tessera_codegen_golden_dir}/pininput
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures)
        target_link_libraries(library_pininput_runtime_tests PRIVATE
            tessera_scene
            tessera_behavior
            tessera_text_edit
            tessera_animation
            tessera_style)
        target_compile_features(library_pininput_runtime_tests PRIVATE cxx_std_23)

        add_test(NAME library_pininput_runtime COMMAND library_pininput_runtime_tests)
    endif ()

    if (EXISTS ${_tessera_codegen_golden_dir}/icon/IconDemo.g.hpp)
        # Issue #530: the library Icon inside a Button, over the committed bases generated from
        # packages/tessera-ui/Icon.tsx and icons/IconGlyph.tsx by library_icon_lowering_tests.
        add_executable(library_icon_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/library_icon_runtime_tests.cpp)

        target_include_directories(library_icon_runtime_tests PRIVATE
            ${_tessera_codegen_golden_dir}/icon
            ${PROJECT_SOURCE_DIR}/tests/unit
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures/icon)
        target_link_libraries(library_icon_runtime_tests PRIVATE
            tessera_scene
            tessera_behavior
            tessera_text_edit
            tessera_animation
            tessera_style
            tessera_accessibility)
        target_compile_features(library_icon_runtime_tests PRIVATE cxx_std_23)

        add_test(NAME library_icon_runtime COMMAND library_icon_runtime_tests)
    endif ()

    if (EXISTS ${_tessera_codegen_golden_dir}/SafeArea.g.hpp AND
        EXISTS ${_tessera_codegen_golden_dir}/SafeAreaDemo.g.hpp AND TARGET tessera_app)
        # ADR-040 (#218): the developer classes (tests/unit/codegen_base/fixtures/SafeArea*.hpp)
        # over the committed bases, generated from packages/tessera-ui/SafeArea.tsx by
        # library_safe_area_lowering_tests.
        add_executable(library_safe_area_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/library_safe_area_runtime_tests.cpp)

        target_include_directories(library_safe_area_runtime_tests PRIVATE
            ${_tessera_codegen_golden_dir}
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures)
        target_compile_definitions(library_safe_area_runtime_tests PRIVATE
            TESSERA_SAFE_AREA_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/safe-area.css")
        target_link_libraries(library_safe_area_runtime_tests PRIVATE
            tessera_app
            tessera_runtime
            tessera_scene
            tessera_text_edit
            tessera_animation
            tessera_style)
        target_compile_features(library_safe_area_runtime_tests PRIVATE cxx_std_23)

        add_test(NAME library_safe_area_runtime COMMAND library_safe_area_runtime_tests)
    endif ()

    if (EXISTS ${_tessera_codegen_golden_dir}/BottomSheetSwitcher.g.hpp AND EXISTS
        ${_tessera_codegen_golden_dir}/BottomSheetSwitcherPage.g.hpp)
        # BottomSheetSwitcher FR3: the generated two-panel page (library_bottomsheet_switcher_
        # lowering_tests) over TestApp, so a swap's focus move and announcement run headless.
        # tessera_testing is declared later, so tests/unit links it onto this target there.
        add_executable(library_bottomsheet_switcher_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/library_bottomsheet_switcher_runtime_tests.cpp)

        target_include_directories(library_bottomsheet_switcher_runtime_tests PRIVATE
            ${_tessera_codegen_golden_dir}
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures)
        target_compile_definitions(library_bottomsheet_switcher_runtime_tests PRIVATE
            TESSERA_BOTTOMSHEET_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/bottomsheet.css")
        target_link_libraries(library_bottomsheet_switcher_runtime_tests PRIVATE
            tessera_accessibility)
        target_compile_features(library_bottomsheet_switcher_runtime_tests PRIVATE cxx_std_23)

        add_test(NAME library_bottomsheet_switcher_runtime
            COMMAND library_bottomsheet_switcher_runtime_tests)
    endif ()

    if (EXISTS ${_tessera_codegen_golden_dir}/topnav/TopNavDemo.g.hpp AND TARGET tessera_app)
        # Issue #1654: the generated TopNav demo (library_topnav_lowering_tests) over TestApp, so
        # the measured More menu split, its keyboard path and the boundary rule run headless.
        # tessera_testing is declared later, so tests/unit links it onto this target there.
        add_executable(library_topnav_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/library_topnav_runtime_tests.cpp)

        target_include_directories(library_topnav_runtime_tests PRIVATE
            ${_tessera_codegen_golden_dir}/topnav
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures)
        target_compile_definitions(library_topnav_runtime_tests PRIVATE
            TESSERA_TOPNAV_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/top-nav.css"
            TESSERA_MENU_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/menu.css"
            TESSERA_ICON_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/icon.css"
            TESSERA_THEME_JSON="${PROJECT_SOURCE_DIR}/packages/tessera-ui/themes/instrument.theme.json")
        target_link_libraries(library_topnav_runtime_tests PRIVATE
            tessera_app
            tessera_style)
        target_compile_features(library_topnav_runtime_tests PRIVATE cxx_std_23)

        add_test(NAME library_topnav_runtime COMMAND library_topnav_runtime_tests)
    endif ()

    add_executable(codegen_size_change_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_size_change_tests.cpp)

    target_link_libraries(codegen_size_change_tests PRIVATE
        tessera_codegen)

    target_compile_definitions(codegen_size_change_tests PRIVATE
        TESSERA_CODEGEN_GOLDEN_DIR="${_tessera_codegen_golden_dir}")

    add_test(NAME codegen_size_change COMMAND codegen_size_change_tests)

    # Animation and transition event props (issue #1318): hand-built IR, the Fader golden, and a
    # runtime test over the real frame pipeline. `codegen_animation_events_tests --write` owns
    # Fader.g.hpp.
    add_executable(codegen_animation_events_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_animation_events_tests.cpp)

    target_link_libraries(codegen_animation_events_tests PRIVATE
        tessera_codegen)

    target_compile_definitions(codegen_animation_events_tests PRIVATE
        TESSERA_CODEGEN_GOLDEN_DIR="${_tessera_codegen_golden_dir}")

    add_test(NAME codegen_animation_events COMMAND codegen_animation_events_tests)

    if (EXISTS ${_tessera_codegen_golden_dir}/Fader.g.hpp)
        add_executable(codegen_animation_events_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_animation_events_runtime_tests.cpp)

        target_include_directories(codegen_animation_events_runtime_tests PRIVATE
            ${_tessera_codegen_golden_dir}
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures/fader)
        target_link_libraries(codegen_animation_events_runtime_tests PRIVATE
            tessera_scene
            tessera_frame
            tessera_runtime)
        target_compile_features(codegen_animation_events_runtime_tests PRIVATE cxx_std_23)

        add_test(NAME codegen_animation_events_runtime
            COMMAND codegen_animation_events_runtime_tests)
    endif ()

    # `environment` hook codegen (docs/specs/jsx-subset-v1.md section 7.1, issue #692): a component
    # that reads `useBreakpoint()` gets the field, the equality-gated host setter and the accessor;
    # a component that reads none gets no surface, so every existing golden stays byte-identical.
    add_executable(codegen_environment_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_environment_tests.cpp)

    target_link_libraries(codegen_environment_tests PRIVATE
        tessera_codegen)

    add_test(NAME codegen_environment COMMAND codegen_environment_tests)

    # ADR-066 item 5 (issue #802): the static context form's generated C++ â€” the consumer's
    # environment field at the `createContext` default, its typed setter, and the provider's
    # `apply_props()` push into the consuming instance.
    add_executable(codegen_context_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_context_tests.cpp)

    target_link_libraries(codegen_context_tests PRIVATE
        tessera_codegen)

    add_test(NAME codegen_context COMMAND codegen_context_tests)

    # Behavior hook codegen (docs/specs/behavior-hooks-v1.md section 9, issue #641): a component
    # that calls a behavior hook gets one `Instance` slot, the public attach/refresh/detach triple
    # the owner calls, and one read accessor per output; a component that calls none gets no
    # surface, so every existing golden stays byte-identical.
    add_executable(codegen_behaviors_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_behaviors_tests.cpp)

    target_link_libraries(codegen_behaviors_tests PRIVATE
        tessera_codegen)

    target_compile_definitions(codegen_behaviors_tests PRIVATE
        TESSERA_CODEGEN_GOLDEN_DIR="${_tessera_codegen_golden_dir}")

    add_test(NAME codegen_behaviors COMMAND codegen_behaviors_tests)

    # The compiled generated base over the committed behavior golden: the component attaches a real
    # `behavior::Instance` through the scene's own router, reads the outputs through the generated
    # accessors, and detaches again. This is the test that proves the wiring is real code and not
    # merely a string the golden test greps.
    if (EXISTS ${_tessera_codegen_golden_dir}/Pressable.g.hpp)
        add_executable(codegen_behaviors_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_behaviors_runtime_tests.cpp)

        target_include_directories(codegen_behaviors_runtime_tests PRIVATE
            ${_tessera_codegen_golden_dir}
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures/pressable)
        target_link_libraries(codegen_behaviors_runtime_tests PRIVATE
            tessera_scene
            tessera_behavior)
        target_compile_features(codegen_behaviors_runtime_tests PRIVATE cxx_std_23)

        add_test(NAME codegen_behaviors_runtime COMMAND codegen_behaviors_runtime_tests)
    endif ()

    # Issue #1174: a nested component's behaviors attach, refresh and detach through its owner.
    if (EXISTS ${_tessera_codegen_golden_dir}/TapHost.g.hpp)
        add_executable(codegen_nested_behaviors_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_nested_behaviors_runtime_tests.cpp)

        target_include_directories(codegen_nested_behaviors_runtime_tests PRIVATE
            ${_tessera_codegen_golden_dir}
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures/nested)
        target_link_libraries(codegen_nested_behaviors_runtime_tests PRIVATE
            tessera_scene
            tessera_behavior)
        target_compile_features(codegen_nested_behaviors_runtime_tests PRIVATE cxx_std_23)

        add_test(NAME codegen_nested_behaviors_runtime
                 COMMAND codegen_nested_behaviors_runtime_tests)
    endif ()

    # Issue #1174: the per-item and conditional forms of the same recursion.
    if (EXISTS ${_tessera_codegen_golden_dir}/LiveList.g.hpp)
        add_executable(codegen_list_behaviors_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_list_behaviors_runtime_tests.cpp)

        target_include_directories(codegen_list_behaviors_runtime_tests PRIVATE
            ${_tessera_codegen_golden_dir}
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures/livelist)
        target_link_libraries(codegen_list_behaviors_runtime_tests PRIVATE
            tessera_scene
            tessera_behavior)
        target_compile_features(codegen_list_behaviors_runtime_tests PRIVATE cxx_std_23)

        add_test(NAME codegen_list_behaviors_runtime
                 COMMAND codegen_list_behaviors_runtime_tests)
    endif ()

    # Issue #1145: a behavior callback option reaches the developer class through the base's
    # dispatch_behavior_accelerator.
    if (EXISTS ${_tessera_codegen_golden_dir}/Saver.g.hpp)
        add_executable(codegen_behavior_callback_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_behavior_callback_runtime_tests.cpp)

        target_include_directories(codegen_behavior_callback_runtime_tests PRIVATE
            ${_tessera_codegen_golden_dir}
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures/saver)
        target_link_libraries(codegen_behavior_callback_runtime_tests PRIVATE
            tessera_scene
            tessera_behavior)
        target_compile_features(codegen_behavior_callback_runtime_tests PRIVATE cxx_std_23)

        add_test(NAME codegen_behavior_callback_runtime
                 COMMAND codegen_behavior_callback_runtime_tests)
    endif ()

    # ADR-040 (#218): the developer classes in tests/unit/codegen_base/fixtures over the committed
    # bases, generated from the hand-built IR in codegen_size_change_tests.
    if (EXISTS ${_tessera_codegen_golden_dir}/Watcher.g.hpp AND EXISTS
        ${_tessera_codegen_golden_dir}/WatchPage.g.hpp)
        add_executable(codegen_size_change_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_size_change_runtime_tests.cpp)

        target_include_directories(codegen_size_change_runtime_tests PRIVATE
            ${_tessera_codegen_golden_dir}
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures/watch)
        target_link_libraries(codegen_size_change_runtime_tests PRIVATE
            tessera_scene
            tessera_layout)
        target_compile_features(codegen_size_change_runtime_tests PRIVATE cxx_std_23)

        add_test(NAME codegen_size_change_runtime COMMAND codegen_size_change_runtime_tests)
    endif ()

    # VirtualList/VirtualGrid item templates: goldens from hand-built IR (the `.tsx` front end
    # cannot author a virtual collection yet) and an integration test that scripts a scroll through
    # the `tessera_virtual` geometry and checks the realized item range.
    add_executable(codegen_virtual_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_virtual_tests.cpp)

    target_link_libraries(codegen_virtual_tests PRIVATE
        tessera_codegen)

    target_compile_definitions(codegen_virtual_tests PRIVATE
        TESSERA_CODEGEN_GOLDEN_DIR="${_tessera_codegen_golden_dir}")

    add_test(NAME codegen_virtual COMMAND codegen_virtual_tests)

    # Dynamic virtual geometry: the re-seed path, the measurement-invalidation rule and the
    # literal-only structural props (one virtual collection geometry, not the whole template).
    add_executable(codegen_virtual_geometry_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_virtual_geometry_tests.cpp)

    target_link_libraries(codegen_virtual_geometry_tests PRIVATE
        tessera_codegen)

    add_test(NAME codegen_virtual_geometry COMMAND codegen_virtual_geometry_tests)

    # The sample library owns the committed golden: `codegen_virtual_tests --write` regenerates
    # tests/golden/codegen/VirtualDemo.*; the guard keeps a fresh worktree configuring before the
    # golden exists.
    # ADR-040 (#218): the developer class in tests/unit/codegen_base/fixtures over the committed
    # golden base. One developer class per component, shared by the three runtime suites.
    if (EXISTS ${_tessera_codegen_golden_dir}/VirtualDemo.g.hpp)
        foreach (_virtual_runtime
                 codegen_virtual_runtime_tests
                 codegen_virtual_scroll_tests
                 codegen_virtual_geometry_runtime_tests)
            add_executable(${_virtual_runtime}
                ${PROJECT_SOURCE_DIR}/tests/unit/${_virtual_runtime}.cpp)
            target_include_directories(${_virtual_runtime} PRIVATE
                ${_tessera_codegen_golden_dir}
                ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures)
            target_link_libraries(${_virtual_runtime} PRIVATE
                tessera_scene
                tessera_virtual)
            target_compile_features(${_virtual_runtime} PRIVATE cxx_std_23)
        endforeach ()

        add_test(NAME codegen_virtual_runtime COMMAND codegen_virtual_runtime_tests)

        # The generated scroll entry point: geometry ownership, overscanned window,
        # measurement feedback/re-anchor, and the edge/throttle `onEndReached` contract.
        add_test(NAME codegen_virtual_scroll COMMAND codegen_virtual_scroll_tests)

        # Dynamic geometry at runtime: the state/prop-driven re-seed path (once per change, not per
        # frame), the measurement-invalidation rule, the re-anchor and its clamp, and the untouched
        # `onEndReached` edge/throttle state.
        add_test(NAME codegen_virtual_geometry_runtime
            COMMAND codegen_virtual_geometry_runtime_tests)
    endif ()

    # Prop-driven structural options on virtual collections: `orientation`/`columns`/`overscan`
    # (and `columnWidth`) re-read their component prop at sync time, so a prop change re-realizes
    # the window. `codegen_dynamic_virtual_tests --write` regenerates
    # tests/golden/codegen/dynamic/DynamicVirtual.g.hpp. The literal golden must not move.
    add_executable(codegen_dynamic_virtual_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_dynamic_virtual_tests.cpp)

    target_link_libraries(codegen_dynamic_virtual_tests PRIVATE tessera_codegen)

    target_compile_definitions(codegen_dynamic_virtual_tests PRIVATE
        TESSERA_CODEGEN_GOLDEN_DIR="${_tessera_codegen_golden_dir}")

    add_test(NAME codegen_dynamic_virtual_options COMMAND codegen_dynamic_virtual_tests)

    # The developer class (tests/unit/codegen_base/fixtures/DynamicVirtual.hpp) over the committed
    # base, so the same translation unit drives the runtime window behavior.
    if (EXISTS ${_tessera_codegen_golden_dir}/dynamic/DynamicVirtual.g.hpp)
        target_compile_definitions(codegen_dynamic_virtual_tests PRIVATE
            TESSERA_DYNAMIC_VIRTUAL_SAMPLE=1)
        target_include_directories(codegen_dynamic_virtual_tests
            PRIVATE
                ${_tessera_codegen_golden_dir}/dynamic
                ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures)
        target_link_libraries(codegen_dynamic_virtual_tests PRIVATE
            tessera_scene
            tessera_virtual)
    endif ()

    # `Path` -> `PaintKind::Vector`: codegen synthesizes an SVG document from the literal props,
    # embeds it as a generated `AssetBundle` and names that asset in the payload. The golden under
    # `vector/` is written by `codegen_vector_payload_tests --write`.
    add_executable(codegen_vector_payload_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_vector_payload_tests.cpp)

    target_link_libraries(codegen_vector_payload_tests PRIVATE
        tessera_codegen
        tessera_assets
        tessera_asset_svg)

    target_compile_definitions(codegen_vector_payload_tests PRIVATE
        TESSERA_CODEGEN_GOLDEN_DIR="${_tessera_codegen_golden_dir}")

    add_test(NAME codegen_vector_payload COMMAND codegen_vector_payload_tests)

    # `Image` -> `PaintKind::Image`: the literal `src` is the embedded-asset path, `decodeSize`
    # maps to `decode_original`, `alt` maps to the accessible name (alt="" is decorative).
    add_executable(codegen_image_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_image_tests.cpp)
    target_link_libraries(codegen_image_tests PRIVATE tessera_codegen)
    add_test(NAME codegen_image COMMAND codegen_image_tests)

    # The `Image` asset-name charset (#1727): export punctuation (`(1)`, `@`, `[final]`) is a
    # valid asset name, and a refused byte is named in the diagnostic. Split from
    # `codegen_image_tests` by the source-size gate.
    add_executable(codegen_image_asset_name_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_image_asset_name_tests.cpp)
    target_link_libraries(codegen_image_asset_name_tests PRIVATE tessera_codegen)
    add_test(NAME codegen_image_asset_name COMMAND codegen_image_asset_name_tests)

    # `<img srcSet sizes>` from TSX, end to end (#1299): the lowercase tag goes through the real
    # front end (alias rewrite -> Image -> sources), `codegen_image_tsx_emit` writes `Gallery.g.hpp`
    # at build time, and the runtime test compiles that generated header and paints the scene. This
    # makes the emitted candidate initializer a compiler-checked artifact: a codegen emitter that
    # drifts from `ImageSourceCandidate` (the `media` field, #1339) fails the build here, not a
    # string match.
    add_executable(codegen_image_tsx_emit
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_image_tsx_emit.cpp)
    target_link_libraries(codegen_image_tsx_emit PRIVATE
        tessera_codegen tessera_lowering tessera_jsx_frontend tessera_react_rules tessera_ir)
    set(_tessera_image_tsx_dir ${CMAKE_CURRENT_BINARY_DIR}/codegen_image_tsx)
    add_custom_command(
        OUTPUT ${_tessera_image_tsx_dir}/ImageTsxGallery.g.hpp
        COMMAND ${CMAKE_COMMAND} -E make_directory ${_tessera_image_tsx_dir}
        COMMAND codegen_image_tsx_emit ${_tessera_image_tsx_dir}
        DEPENDS codegen_image_tsx_emit
        VERBATIM)
    add_executable(codegen_image_tsx_runtime_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_image_tsx_runtime_tests.cpp
        ${_tessera_image_tsx_dir}/ImageTsxGallery.g.hpp)
    target_include_directories(codegen_image_tsx_runtime_tests PRIVATE
        ${_tessera_image_tsx_dir}
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures)
    target_link_libraries(codegen_image_tsx_runtime_tests PRIVATE
        tessera_scene tessera_paint tessera_appfw_core)
    target_compile_features(codegen_image_tsx_runtime_tests PRIVATE cxx_std_23)
    add_test(NAME codegen_image_tsx_runtime
        COMMAND codegen_image_tsx_runtime_tests)
    # Network images from TSX (#1300): the same generated directory, a literal https Image and a
    # dynamic src driven through the generated apply_state against a scripted source.
    add_executable(codegen_image_remote_runtime_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_image_remote_runtime_tests.cpp
        ${_tessera_image_tsx_dir}/ImageTsxGallery.g.hpp)
    target_include_directories(codegen_image_remote_runtime_tests PRIVATE
        ${_tessera_image_tsx_dir}
        ${PROJECT_SOURCE_DIR}/tests/unit
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures)
    target_link_libraries(codegen_image_remote_runtime_tests PRIVATE
        tessera_scene tessera_paint tessera_appfw_core)
    target_compile_features(codegen_image_remote_runtime_tests PRIVATE cxx_std_23)
    add_test(NAME codegen_image_remote_runtime COMMAND codegen_image_remote_runtime_tests)

    # The project image bundle end to end: `assets.images` -> `<module>_images.hpp`, and the
    # `Image` node's payload names the same asset (#1299 slice 1). Runs the built CLI, like
    # `codegen_cli_tests`, so it skips where a subprocess is unavailable.
    if (NOT CMAKE_CROSSCOMPILING AND NOT CMAKE_SYSTEM_NAME MATCHES "^(iOS|tvOS|watchOS)$")
        add_executable(project_images_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/project_images_tests.cpp)
        target_link_libraries(project_images_tests PRIVATE tessera_codegen)
        add_test(NAME project_images
            COMMAND project_images_tests
                ${PROJECT_SOURCE_DIR}/tests/fixtures/assets
                $<TARGET_FILE:tessera_codegen_cli>
                ${PROJECT_SOURCE_DIR}
                ${CMAKE_CXX_COMPILER})
    endif ()

    # Issue #530: `currentColor` on a `Path` is a tint (white document, tint_current_color).
    add_executable(codegen_vector_tint_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_vector_tint_tests.cpp)
    target_link_libraries(codegen_vector_tint_tests PRIVATE tessera_codegen)
    add_test(NAME codegen_vector_tint COMMAND codegen_vector_tint_tests)

    # The developer class (tests/unit/codegen_base/fixtures/VectorIcon.hpp) over the committed base.
    # The runtime payload test is its own executable (split when the payload test neared the limit).
    if (EXISTS ${_tessera_codegen_golden_dir}/vector/VectorIcon.g.hpp)
        target_compile_definitions(codegen_vector_payload_tests PRIVATE
            TESSERA_VECTOR_SAMPLE=1)
        target_include_directories(codegen_vector_payload_tests
            PRIVATE
                ${_tessera_codegen_golden_dir}/vector
                ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures)
        target_link_libraries(codegen_vector_payload_tests PRIVATE tessera_scene)

        add_executable(codegen_vector_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_vector_runtime_tests.cpp)
        target_link_libraries(codegen_vector_runtime_tests PRIVATE
            tessera_scene tessera_assets tessera_asset_svg)
        target_include_directories(codegen_vector_runtime_tests
            PRIVATE
                ${_tessera_codegen_golden_dir}/vector
                ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures)
        add_dependencies(codegen_vector_runtime_tests codegen_vector_payload_tests
                         codegen_base_fixtures_compile)
        add_test(NAME codegen_vector_runtime COMMAND codegen_vector_runtime_tests)
    endif ()

    # CPU paint golden for a synthesized payload: the generated component -> payload asset name ->
    # generated bundle -> SVG decode -> ThorVG raster -> textured blit, compared with a committed
    # baseline at tolerance 0. Skips cleanly without ThorVG.
    if (TARGET codegen_base_fixtures_compile AND TESSERA_ENABLE_THORVG)
        add_executable(codegen_vector_paint_golden_tests
            ${PROJECT_SOURCE_DIR}/tests/gpu/codegen_vector_paint_golden_tests.cpp)
        target_include_directories(codegen_vector_paint_golden_tests
            PRIVATE
                ${PROJECT_SOURCE_DIR}/tools/poc/batched2d
                ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures
                ${_tessera_codegen_base_fixture_dir}/vicon)
        # The generated base and asset bundle are written by the fixture tool's custom command.
        add_dependencies(codegen_vector_paint_golden_tests codegen_base_fixtures_compile)
        target_link_libraries(codegen_vector_paint_golden_tests PRIVATE
            tessera_paint
            tessera_scene
            tessera_software
            tessera_path
            tessera_asset_svg
            tessera_golden
            tessera_stb)
        add_test(NAME codegen_vector_paint_golden
            COMMAND codegen_vector_paint_golden_tests
                ${PROJECT_SOURCE_DIR}/tests/golden/baseline/codegen/vector_payload_cpu.png)
    endif ()

    # `Field` as a library component on the ordinary component path: a framework import names the
    # built-in component, lowering emits an ordinary `Component` node with the documented prop
    # records, and the static Children slot carries the caller's widget.
    add_executable(forms_lowering_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/forms_lowering_tests.cpp)

    target_link_libraries(forms_lowering_tests PRIVATE
        tessera_lowering
        tessera_jsx_frontend
        tessera_react_rules
        tessera_ir)

    add_test(NAME forms_lowering COMMAND forms_lowering_tests)

    # Focusable `View`/`Text` (issue #226): tabIndex/autoFocus/key and focus events through lowering,
    # codegen and the headless input router, plus the role and name diagnostics.
    add_executable(focusable_view_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/focusable_view_tests.cpp)

    target_link_libraries(focusable_view_tests PRIVATE
        tessera_codegen
        tessera_lowering
        tessera_jsx_frontend
        tessera_react_rules
        tessera_ir
        tessera_scene)

    add_test(NAME focusable_view COMMAND focusable_view_tests)

    # Guarded handler statements (issue #236): `guard && setter(...)` through lowering, the evaluator
    # and codegen.
    add_executable(guarded_handler_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/guarded_handler_tests.cpp)

    target_link_libraries(guarded_handler_tests PRIVATE
        tessera_codegen
        tessera_lowering
        tessera_jsx_frontend
        tessera_react_rules
        tessera_ir
        tessera_ir_eval
        tessera_text_edit
        tessera_scene)

    add_test(NAME guarded_handler COMMAND guarded_handler_tests)

    # Behavior primitives (issue #236): packages/tessera-ui/primitives/*.tsx through lowering, codegen
    # and the IR evaluator.
    add_executable(primitives_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/primitives_tests.cpp)

    target_link_libraries(primitives_tests PRIVATE
        tessera_codegen
        tessera_lowering
        tessera_jsx_frontend
        tessera_react_rules
        tessera_ir
        tessera_ir_eval)

    target_compile_definitions(primitives_tests PRIVATE
        TESSERA_PRIMITIVES_DIR="${PROJECT_SOURCE_DIR}/packages/tessera-ui/primitives")

    add_test(NAME primitives COMMAND primitives_tests)

    # `Field` codegen: the real built-in Field IR declaration plus a form with two instances, the prop
    # matrix (value and callback props), the static Children slot, the golden and determinism.
    add_executable(forms_codegen_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/forms_codegen_tests.cpp)

    target_link_libraries(forms_codegen_tests PRIVATE tessera_codegen tessera_lowering)

    target_compile_definitions(forms_codegen_tests PRIVATE
        TESSERA_CODEGEN_GOLDEN_DIR="${_tessera_codegen_golden_dir}")

    add_test(NAME forms_codegen COMMAND forms_codegen_tests)

    # The developer classes (tests/unit/codegen_base/fixtures/{Field,Form,FieldPage,FormPage}.hpp)
    # over the committed bases, generated from the library IR by
    # `forms_codegen_tests --write`.
    if (EXISTS ${_tessera_codegen_golden_dir}/FormPage.g.hpp AND EXISTS
        ${_tessera_codegen_golden_dir}/FieldPage.g.hpp AND EXISTS
        ${_tessera_codegen_golden_dir}/NativeFieldPage.g.hpp)
        add_executable(forms_codegen_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/forms_codegen_runtime_tests.cpp)

        target_include_directories(forms_codegen_runtime_tests PRIVATE
            ${_tessera_codegen_golden_dir}
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures)
        # The generated editors of the form-bound widgets (issue #1140 item 2).
        target_link_libraries(forms_codegen_runtime_tests PRIVATE
            tessera_forms
            tessera_runtime
            tessera_scene
            tessera_text_edit
            tessera_virtual)
        target_compile_features(forms_codegen_runtime_tests PRIVATE cxx_std_23)

        add_test(NAME forms_codegen_runtime COMMAND forms_codegen_runtime_tests)

        # Issue #1140 item 2: Enter in a form-bound TextInput submits the form (the runtime
        # half of the Enter proof; the codegen half is in forms_codegen).
        add_executable(forms_enter_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/forms_enter_runtime_tests.cpp)

        target_include_directories(forms_enter_runtime_tests PRIVATE
            ${_tessera_codegen_golden_dir}
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures)
        target_link_libraries(forms_enter_runtime_tests PRIVATE
            tessera_forms
            tessera_runtime
            tessera_scene
            tessera_text_edit
            tessera_virtual)
        target_compile_features(forms_enter_runtime_tests PRIVATE cxx_std_23)

        add_test(NAME forms_enter_runtime COMMAND forms_enter_runtime_tests)

        # Issue #1140 item 1: the synthesized native Field binds like an explicit one
        # (split out of forms_codegen_runtime_tests at the file-size limit).
        add_executable(native_field_runtime_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/native_field_runtime_tests.cpp)

        target_include_directories(native_field_runtime_tests PRIVATE
            ${_tessera_codegen_golden_dir}
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures)
        target_link_libraries(native_field_runtime_tests PRIVATE
            tessera_forms
            tessera_runtime
            tessera_scene
            tessera_text_edit)
        target_compile_features(native_field_runtime_tests PRIVATE cxx_std_23)

        add_test(NAME native_field_runtime COMMAND native_field_runtime_tests)
    endif ()

    # `Form` binding rejection matrix: explicit controller-owned Field props, malformed seeds,
    # duplicate names, unsupported validators and nested Forms are rejected loudly.
    add_executable(forms_form_codegen_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/forms_form_codegen_tests.cpp)

    target_link_libraries(forms_form_codegen_tests PRIVATE
        tessera_codegen
        tessera_lowering)

    target_compile_definitions(forms_form_codegen_tests PRIVATE
        TESSERA_CODEGEN_GOLDEN_DIR="${_tessera_codegen_golden_dir}")

    add_test(NAME forms_form_codegen COMMAND forms_form_codegen_tests)

    # Issue #1140 item 5: submit/reset buttons inside list item templates bind the one
    # enclosing Form; a Form/Field component inside a template stays deferred.
    add_executable(forms_template_codegen_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/forms_template_codegen_tests.cpp)

    target_link_libraries(forms_template_codegen_tests PRIVATE
        tessera_codegen
        tessera_lowering)

    add_test(NAME forms_template_codegen COMMAND forms_template_codegen_tests)

    # The machine-readable diagnostics document (issue #165, docs/specs/compiler-diagnostics-v1.md):
    # the CLI's --diagnostics-json output, its span fidelity against the printed diagnostic, and the
    # document's determinism. In process, no subprocess: it runs the real `cli::run()`, so it needs
    # no %TEMP% write and works in a confined sandbox.
    add_executable(codegen_diagnostics_json_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_diagnostics_json_tests.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/diagnostics_json.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/diagnostic_record.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/diagnose.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate.cpp
    ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_inputs.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/regenerate_source_file.cpp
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
    target_link_libraries(codegen_diagnostics_json_tests PRIVATE tessera_message_format tessera_harness)

    target_include_directories(codegen_diagnostics_json_tests
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)

    target_link_libraries(codegen_diagnostics_json_tests PRIVATE
        tessera_codegen
        tessera_harness
        tessera_services_manifest
        tessera_ir_ids
        tessera_lowering
        tessera_css_module
        tessera_style
        tessera_image)

    # The scratch directory lives under the build tree, never %TEMP%: a confined sandbox denies a
    # child process writing there, and keeping it here also makes a failed run inspectable.
    add_test(NAME codegen_diagnostics_json
        COMMAND codegen_diagnostics_json_tests
                ${CMAKE_CURRENT_BINARY_DIR}/codegen_diagnostics_json_tests-work)

    add_executable(codegen_cli_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_cli_tests.cpp)

    target_link_libraries(codegen_cli_tests PRIVATE tessera_codegen)

    # iOS/tvOS/watchOS do not expose system(); the CLI tests skip there (printed reason).
    if (CMAKE_SYSTEM_NAME MATCHES "^(iOS|tvOS|watchOS)$")
        target_compile_definitions(codegen_cli_tests PRIVATE TESSERA_NO_SUBPROCESS=1)
    endif ()

    add_test(NAME codegen_cli
        COMMAND codegen_cli_tests ${_tessera_codegen_demo_src} $<TARGET_FILE:tessera_codegen_cli>)

    # Import safety of the CLI (issues #1509, #1520): a stylesheet import cannot read outside the
    # project root, and an over-deep import chain is a diagnostic rather than a stack overflow. In
    # process, no subprocess: it runs the real `cli::run()`, so it works in a confined sandbox.
    add_executable(codegen_import_safety_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_import_safety_tests.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/diagnostics_json.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/diagnostic_record.cpp
        ${PROJECT_SOURCE_DIR}/tools/codegen/diagnose.cpp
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
    target_include_directories(codegen_import_safety_tests
        PRIVATE ${PROJECT_SOURCE_DIR}/tools/codegen)
    target_link_libraries(codegen_import_safety_tests PRIVATE
        tessera_codegen
        tessera_harness
        tessera_services_manifest
        tessera_ir_ids
        tessera_lowering
        tessera_css_module
        tessera_style
        tessera_image)
    add_test(NAME codegen_import_safety
        COMMAND codegen_import_safety_tests
                ${CMAKE_CURRENT_BINARY_DIR}/codegen_import_safety_tests-work)

    # A warning-only run exits 0 (#1299 decision 2). Its own executable rather than another block in
    # `codegen_cli_tests`, which is at its 500-line budget: one contract, one subject.
    add_executable(codegen_cli_warning_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_cli_warning_tests.cpp)
    target_link_libraries(codegen_cli_warning_tests PRIVATE tessera_codegen)
    if (CMAKE_SYSTEM_NAME MATCHES "^(iOS|tvOS|watchOS)$")
        target_compile_definitions(codegen_cli_warning_tests PRIVATE TESSERA_NO_SUBPROCESS=1)
    endif ()
    add_test(NAME codegen_cli_warning
        COMMAND codegen_cli_warning_tests $<TARGET_FILE:tessera_codegen_cli>)

    # `ui.cost` of tessera.json (issue #1392): the limits of the cost warnings. Its own executable for
    # the same reason; the scratch directory lives under the build tree, never %TEMP%.
    add_executable(codegen_cli_cost_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/codegen_cli_cost_tests.cpp)
    target_link_libraries(codegen_cli_cost_tests PRIVATE tessera_codegen)
    if (CMAKE_SYSTEM_NAME MATCHES "^(iOS|tvOS|watchOS)$")
        target_compile_definitions(codegen_cli_cost_tests PRIVATE TESSERA_NO_SUBPROCESS=1)
    endif ()
    add_test(NAME codegen_cli_cost
        COMMAND codegen_cli_cost_tests $<TARGET_FILE:tessera_codegen_cli>
                ${CMAKE_CURRENT_BINARY_DIR}/codegen_cli_cost_tests-work)

    # `compiler` of tessera.json, `--remarks` and `--dump-ir-after` (ADR-097): the optimize stage's
    # user-facing switches, through the built CLI. The scratch directory lives under the build tree.
    add_executable(optimize_config_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/optimize_config_tests.cpp)
    target_include_directories(optimize_config_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)
    add_test(NAME optimize_config
        COMMAND optimize_config_tests $<TARGET_FILE:tessera_codegen_cli>
                ${CMAKE_CURRENT_BINARY_DIR}/optimize_config_tests-work)

    # `tessera.json` `permissions` (issue #451, permissions-v1.md section 7). Its own executable rather
    # than another block in `codegen_cli_tests`, which is at its file-size budget: one config key, one
    # subject. Host-only like the CLI test above, because it runs the built CLI through `std::system`.
    if (NOT CMAKE_CROSSCOMPILING AND NOT CMAKE_SYSTEM_NAME MATCHES "^(iOS|tvOS|watchOS)$")
        add_executable(permissions_config_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/permissions_config_tests.cpp)
        target_include_directories(permissions_config_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)

        add_test(NAME permissions_config
            COMMAND permissions_config_tests $<TARGET_FILE:tessera_codegen_cli>)

        # `tessera.json` `dependencies` and its `modules` key (issue #983).
        add_executable(dependencies_config_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/dependencies_config_tests.cpp)
        target_include_directories(dependencies_config_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)

        add_test(NAME dependencies_config
            COMMAND dependencies_config_tests $<TARGET_FILE:tessera_codegen_cli>)

        # The default-locale catalog of a run: derived from `tessera.json` `i18n`, key check and the
        # unused-key report (issues #1105, #1108).
        add_executable(codegen_catalog_cli_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_catalog_cli_tests.cpp)
        target_include_directories(codegen_catalog_cli_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)

        add_test(NAME codegen_catalog_cli
            COMMAND codegen_catalog_cli_tests $<TARGET_FILE:tessera_codegen_cli>)

        # Add-on fields of `tessera-package.json` through the driver (ADR-082 slices 1 and 6).
        add_executable(add_on_manifest_cli_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/add_on_manifest_cli_tests.cpp)
        target_include_directories(add_on_manifest_cli_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)

        add_test(NAME add_on_manifest_cli
            COMMAND add_on_manifest_cli_tests $<TARGET_FILE:tessera_codegen_cli>)

        # Add-on services and elements merged into the project registries (ADR-082 slice 3).
        add_executable(add_on_merge_cli_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/add_on_merge_cli_tests.cpp)
        target_include_directories(add_on_merge_cli_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)

        add_test(NAME add_on_merge_cli
            COMMAND add_on_merge_cli_tests $<TARGET_FILE:tessera_codegen_cli>)

        # Add-on stylesheets, assets, shaders and native paths merged and diagnosed (ADR-082
        # slice 4).
        add_executable(add_on_resources_cli_tests
            ${PROJECT_SOURCE_DIR}/tests/unit/add_on_resources_cli_tests.cpp)
        target_include_directories(add_on_resources_cli_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)

        add_test(NAME add_on_resources_cli
            COMMAND add_on_resources_cli_tests $<TARGET_FILE:tessera_codegen_cli>)

        # cmake/TesseraAddOns.cmake: an application configured with an add-on builds its native
        # source, compiles its shader with glslc and embeds its assets (ADR-082 slice 4). Needs
        # glslc; the fixture is a standalone project, so it does not touch this build tree.
        find_program(TESSERA_ADD_ONS_GLSLC NAMES glslc
            HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{VULKAN_SDK}/bin")
        if (TESSERA_ADD_ONS_GLSLC)
            add_test(NAME add_ons_cmake
                COMMAND ${CMAKE_COMMAND}
                    -DTESSERA_SOURCE_DIR=${PROJECT_SOURCE_DIR}
                    -DBINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}/add-ons-cmake
                    -DGENERATOR=${CMAKE_GENERATOR}
                    -DBUILD_TYPE=$<IF:$<CONFIG:>,Debug,$<CONFIG>>
                    -DGLSLC=${TESSERA_ADD_ONS_GLSLC}
                    -P ${PROJECT_SOURCE_DIR}/tests/cmake/add_ons/run.cmake)
        endif ()
    endif ()

    # The demo target only exists on host builds (see the cross-compiling guard above).
    if (NOT CMAKE_CROSSCOMPILING)
        add_test(NAME sample_compile
            COMMAND ${CMAKE_COMMAND} --build ${PROJECT_BINARY_DIR} --target tessera_compiler_demo)
        # This test drives the build directory, like the codegen_base_* negatives above: without the
        # lock a parallel ctest run has two `--build` processes in one tree and one of them loses
        # (the failure mode #353 fixed for the negatives). It never failed alone, only under
        # `--parallel`.
        set_tests_properties(sample_compile PROPERTIES
            RESOURCE_LOCK tessera_codegen_negative_build)

        # `#line` mapping to TSX (issue #78): the directives (default off, so the goldens above do
        # not move) and one real negative compile whose diagnostics must name TSX lines, not lines
        # of the generated base. Kept in its own file so this list stays readable.
        include(${CMAKE_CURRENT_SOURCE_DIR}/line_map_tests.cmake)

        # ADR-103: object-literal record props on a component reference (emit tool + runtime).
        include(${CMAKE_CURRENT_SOURCE_DIR}/record_prop_tests.cmake)

        # ADR-126: the Stage element, compiled versus evaluated (emit tool + runtime).
        include(${CMAKE_CURRENT_SOURCE_DIR}/stage_tests.cmake)

        # ADR-135: the FlowFigure element, compiled (emit tool + runtime).
        include(${CMAKE_CURRENT_SOURCE_DIR}/flow_figure_tests.cmake)
    endif ()
endif ()
