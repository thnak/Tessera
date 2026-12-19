# SPDX-License-Identifier: MIT

# The CSS tokenizer is scene-free (it includes only its own header, `<cstdlib>` and `<string>`), so
# it is its own target: the compiler's CSS-module scan tokenizes a module file without linking the
# scene graph, the cascade or the rest of the style engine. The headers stay where they are
# (`include/tessera/ui/style/{token,tokenizer}.hpp`), so the public API baseline does not move.
add_library(tessera_css_tokenizer STATIC tokenizer.cpp)
target_include_directories(tessera_css_tokenizer PUBLIC ${PROJECT_SOURCE_DIR}/include)
target_compile_features(tessera_css_tokenizer PUBLIC cxx_std_23)

add_library(tessera_style STATIC
    accent_signal.cpp
    backdrop_filter.cpp
    blend_mode.cpp
    filter_value.cpp
    math_function.cpp
    cascade.cpp
    computed_style.cpp
    computed_style_text.cpp
    computed_value_text.cpp
    computed_value.cpp
    # Typed `NodeMetadata` inline-style setters (ADR-085 slice 6); they call this library's
    # canonical text/parse helpers, so they cannot live in `tessera_scene`.
    inline_style_setters.cpp
    aggregate_table.cpp
    typed_tables_box.cpp
    aggregate_values.cpp
    clip_path_values.cpp
    shadow_values.cpp
    transform_value.cpp
    transform_eval.cpp
    style_interner.cpp
    matched_style_memo.cpp
    inherited_property.cpp
    # The effective-style view of a computed style: the delta merged with the shared defaults, as a
    # two-range merge that allocates nothing (issue #735, slice F).
    cascade_properties.cpp
    cascade_typed_readers.cpp
    cascade_aggregate.cpp
    font_size.cpp
    font_misc_values.cpp
    font_pack.cpp
    color.cpp
    color_functions.cpp
    color_spaces.cpp
    color_relative.cpp
    color_relative_origin.cpp
    color_relative_substitute.cpp
    color_space_convert.cpp
    gradient.cpp
    background_layers.cpp
    layer_geometry.cpp
    mask_layers.cpp
    property_mask.cpp
    gradient_internal.cpp
    gradient_mixed.cpp
    gradient_linear.cpp
    gradient_radial.cpp
    gradient_conic.cpp
    property_background.cpp
    list_style.cpp
    property_list_style.cpp
    counters.cpp
    scene_style_counters.cpp
    property_text_decoration.cpp
    property_container.cpp
    property_registration.cpp
    # The `@property` syntax grammar and canonical serializer, shared by registration-time
    # `initial-value` validation and typed computed values, plus the computed-value lookup/typing
    # entry point (issue #1307 V1.1).
    property_syntax.cpp
    custom_property_typed.cpp
    # Typed interpolation of a registered custom property (animation of `@property`).
    custom_property_interpolate.cpp
    font_variant.cpp
    font_feature_values.cpp
    font_variant_alternates.cpp
    property_font.cpp
    property_font_variant.cpp
    text_decoration.cpp
    color_names.cpp
    color_oklch.cpp
    component_parts.cpp
    compiled_stylesheet.cpp
    compiled_stylesheet_append.cpp
    compiled_stylesheet_match.cpp
    # The component-host `display: contents` default (issue #1237, ADR-136), split out so the
    # cascade file stays under the source-size gate.
    host_display.cpp
    static_stylesheet_flatten.cpp
    static_stylesheet_materialize.cpp
    static_stylesheet_emit.cpp
    container_query.cpp
    contrast.cpp
    cursor_value.cpp
    grid_values.cpp
    grid_style.cpp
    text_readers.cpp
    grid_template.cpp
    grid_areas.cpp
    interaction_style.cpp
    interaction_values.cpp
    touch_action.cpp
    keyframes.cpp
    logical_properties.cpp
    media_query.cpp
    media_query_parse.cpp
    viewport_units.cpp
    parser.cpp
    prepared_stylesheet.cpp
    prepared_stylesheet_media.cpp
    css_import.cpp
    scope_prelude.cpp
    scope_resolve.cpp
    compiled_stylesheet_attached.cpp
    scene_style_attach.cpp
    style_environment.cpp
    window_environment.cpp
    var_color.cpp
    var_scan.cpp
    deferred_shorthand.cpp
    stylesheet_blob_read.cpp
    stylesheet_blob_write.cpp
    property_registry.cpp
    property_registry_expand.cpp
    property_registry_extra.cpp
    property_value_validation.cpp
    # The registry's initial values, indexed by the stable small id a computed style's delta is read
    # against (issue #735, slices E and F). Its own translation unit so the registry table and the
    # lookup stay under the source line limit.
    style_defaults.cpp
    # The node half of SafeArea (safe-area-v1.md sections 3 and 11, issue #408): the `tsafe` token
    # parsing and the one padding/margin writer the app host AND the design-time preview both call.
    # It lives here so the two layout consumers share one implementation instead of a preview-only
    # copy, which is the "no parallel layout path" rule in issue #408.
    safe_area_style.cpp
    # The layout half of a computed style, as a digest (issue #735, slice A). It lives here rather
    # than in `tessera_layout` because layout depends on style, not the other way round; the layout
    # signature folds it in and the layout-unchanged gate compares it across a restyle.
    layout_digest.cpp
    scene_style.cpp
    slot_table.cpp
    scene_style_capture.cpp
    scroll_snap_style.cpp
    scroll_snap_values.cpp
    outline_values.cpp
    svg_paint_values.cpp
    property_all.cpp
    property_outline.cpp
    ui_misc_values.cpp
    text_flow_values.cpp
    scroll_style_sync.cpp
    supports.cpp
    supports_parser.cpp
    selector.cpp
    selector_locality.cpp
    selector_specificity.cpp
    selector_index.cpp
    selector_match.cpp
    selector_match_helpers.cpp
    selector_has.cpp
    selector_parts.cpp
    # The selector list printed back from its parsed form: the fallback for a sheet that arrived as
    # a blob, whose authored text is not carried (docs/specs/compiled-stylesheet-v1.md section 5).
    selector_text.cpp
    selector_support.cpp
    theme_asset.cpp
    theme_asset_blob.cpp
    theme_generate.cpp
    theme_generate_json.cpp
    theme_generate_roles.cpp
    theme_generate_tokens.cpp
    theme_solve.cpp
    theme_source_build.cpp
    theme_source_parse.cpp
    theme_stylesheet.cpp
    transform.cpp
    ua_stylesheet.cpp
    var_resolve.cpp)

target_include_directories(tessera_style PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_link_libraries(tessera_style PUBLIC tessera_scene)
# The tokenizer split above: `tessera_style` keeps its own tokenizer, and the compiler's CSS-module
# scan links the same one instead of a second copy.
target_link_libraries(tessera_style PUBLIC tessera_css_tokenizer)
# The SafeArea inset arithmetic and the fold-posture mapping are the platform-NEUTRAL half of the
# HAL (`tessera_hal_metrics`), deliberately not `tessera_hal_window`: this library builds for Wasm,
# where no OS window backend exists, and ADR-020's rule is that UI code sees normalized types only.
target_link_libraries(tessera_style PUBLIC tessera_hal_metrics)
# The theme asset is parsed at build time with the harness JSON decoder
# (docs/specs/stylesheet-v1.md section 9.1); the engine never parses it at run time.
target_link_libraries(tessera_style PRIVATE tessera_harness)

target_compile_features(tessera_style PUBLIC cxx_std_23)

# `tessera theme --seed <color>` (issue #79, ADR-047 item 5): the CLI for the token-set generator.
# It is registered from this module, not from the root CMakeLists.txt, on the same precedent as
# `tessera_codegen_cli` in src/compiler/codegen -- the module that owns the library registers the
# tool that drives it. The binary is `tessera_theme` so the future `tessera` driver can forward its
# arguments, exactly as `tessera icons add` does.
add_executable(tessera_theme
    ${PROJECT_SOURCE_DIR}/tools/theme/src/main.cpp)

target_link_libraries(tessera_theme PRIVATE tessera_style)

# Glass style surface (issue #244): grammar, UnsupportedValue, initial value, alias and @supports.
# Registered here, not in the shared tests/unit registry, so a lane adding tests never edits a file
# another lane is working in.
# The Studio's theme generator module (issue #1017): the seed action of the Theme panel. ES6
# modularized with no entry point, like tessera_format (tools/fmt/CMakeLists.txt). Only the Wasm lane
# links it; the host lanes build the same entry into theme_generate_entry_tests below.
if (EMSCRIPTEN)
    add_executable(tessera_theme_wasm ${CMAKE_CURRENT_SOURCE_DIR}/theme_generate_entry.cpp)
    target_link_libraries(tessera_theme_wasm PRIVATE tessera_style)
    set_target_properties(tessera_theme_wasm PROPERTIES OUTPUT_NAME tessera_theme_gen)
    target_link_options(tessera_theme_wasm PRIVATE
        --no-entry
        -sMODULARIZE=1
        -sEXPORT_ES6=1
        -sEXPORT_NAME=createTesseraTheme
        -sENVIRONMENT=web,worker,node
        -sALLOW_MEMORY_GROWTH=1
        -sEXPORTED_FUNCTIONS=["_tessera_theme_generate","_tessera_theme_last_error","_tessera_free","_malloc","_free"]
        -sEXPORTED_RUNTIME_METHODS=["UTF8ToString","lengthBytesUTF8","stringToUTF8"])
endif ()

if (TESSERA_BUILD_TESTS)
    enable_testing()

    add_executable(glass_style_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/glass_style_tests.cpp)
    target_link_libraries(glass_style_tests PRIVATE tessera_style)
    add_test(NAME glass_style COMMAND glass_style_tests)

    # Interaction properties (issue #247): pointer-events in hit testing, user-select as the
    # selection gate, @supports answers and the unsupported-value diagnostics.
    add_executable(interaction_style_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/interaction_style_tests.cpp)
    target_link_libraries(interaction_style_tests PRIVATE tessera_style)
    add_test(NAME interaction_style COMMAND interaction_style_tests)

    # CSS Grid subset (issue #249): the registry entries, the `gap`/`place-self` shorthands, the
    # shared value grammar and the `@supports` answers.
    add_executable(grid_style_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/grid_style_tests.cpp)
    target_link_libraries(grid_style_tests PRIVATE tessera_style)
    add_test(NAME grid_style COMMAND grid_style_tests)

    # The grid remainder (issue #1305): auto tracks, named lines, areas, fit-content() and dense.
    add_executable(grid_extras_style_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/grid_extras_style_tests.cpp)
    target_link_libraries(grid_extras_style_tests PRIVATE tessera_style)
    add_test(NAME grid_extras_style COMMAND grid_extras_style_tests)

    # `::part()` (issue #235): selector parse, specificity, matching across the component boundary,
    # the undeclared-part diagnostic and the compiled-stylesheet round trip. Registered here for the
    # same reason as the glass lane above.
    add_executable(part_pseudo_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/part_pseudo_tests.cpp)
    target_link_libraries(part_pseudo_tests PRIVATE tessera_style)
    add_test(NAME part_pseudo COMMAND part_pseudo_tests)

    # The `part` attribute path (issue #235): JSX -> IR prop -> generated `set_part`, and the
    # component name a host node carries. Registered here for the same reason.
    add_executable(part_attribute_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/part_attribute_tests.cpp)
    target_link_libraries(part_attribute_tests PRIVATE
        tessera_codegen
        tessera_lowering
        tessera_ir)
    add_test(NAME part_attribute COMMAND part_attribute_tests)

    # The component-host default (issue #1237, ADR-136): generated hosts carry no display
    # declaration, including hosts of size-observing roots. Registered here beside the other
    # host-name checks.
    add_executable(component_host_codegen_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/component_host_codegen_tests.cpp)
    target_link_libraries(component_host_codegen_tests PRIVATE
        tessera_codegen
        tessera_lowering
        tessera_ir)
    add_test(NAME component_host_codegen COMMAND component_host_codegen_tests)

    # The V1 compatibility matrix and the registry must agree (issue #250). The matrix's property
    # list is a machine-readable file next to the spec, so the test reads it instead of parsing the
    # markdown table. Registered here for the same reason as the lanes above.
    add_executable(property_registry_matrix_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/property_registry_matrix_tests.cpp)
    target_link_libraries(property_registry_matrix_tests PRIVATE tessera_style)
    target_compile_definitions(property_registry_matrix_tests PRIVATE
        TESSERA_STYLESHEET_SPEC_DIR="${PROJECT_SOURCE_DIR}/docs/specs")
    add_test(NAME property_registry_matrix COMMAND property_registry_matrix_tests)

    # The schema inline-style table and the registry must agree (issue #272). This is the only place
    # both are visible: `tessera_schema` may not link the UI module, so the table is hand-maintained
    # and this test is the seam that keeps the two from drifting again. Registered here for the same
    # reason as the lanes above; the link to `tessera_schema` is a test-only edge, not a library one.
    add_executable(schema_style_registry_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/schema_style_registry_tests.cpp)
    target_link_libraries(schema_style_registry_tests PRIVATE tessera_style tessera_schema)
    add_test(NAME schema_style_registry COMMAND schema_style_registry_tests)

    # Theme generation from one seed color (issue #79, ADR-047 item 5). Four lanes, registered
    # here for the same reason as the lanes above:
    #   color_oklch     the OKLCH/sRGB math with published reference vectors
    #   theme_contrast  the WCAG 2.2 checker, its role table and the floors per role
    #   theme_generate  the generator across the hue wheel, determinism and identical token sets
    #   theme_golden    byte goldens for the hard seeds, in tests/golden/theme
    add_executable(color_oklch_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/color_oklch_tests.cpp)
    target_link_libraries(color_oklch_tests PRIVATE tessera_style)
    add_test(NAME color_oklch COMMAND color_oklch_tests)

    add_executable(theme_contrast_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/theme_contrast_tests.cpp)
    target_link_libraries(theme_contrast_tests PRIVATE tessera_style)
    add_test(NAME theme_contrast COMMAND theme_contrast_tests)

    add_executable(theme_generate_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/theme_generate_tests.cpp)
    target_link_libraries(theme_generate_tests PRIVATE tessera_style)
    add_test(NAME theme_generate COMMAND theme_generate_tests)

    add_executable(theme_golden_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/theme_golden_tests.cpp)
    target_link_libraries(theme_golden_tests PRIVATE tessera_style)
    target_compile_definitions(theme_golden_tests PRIVATE
        TESSERA_THEME_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/theme")
    add_test(NAME theme_golden COMMAND theme_golden_tests)

    # The generator's C ABI, the same functions the Studio's Wasm module exports (issue #1017).
    add_executable(theme_generate_entry_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/theme_generate_entry_tests.cpp
        theme_generate_entry.cpp)
    target_include_directories(theme_generate_entry_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(theme_generate_entry_tests PRIVATE tessera_style)
    target_compile_definitions(theme_generate_entry_tests PRIVATE
        TESSERA_THEME_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/theme")
    add_test(NAME theme_generate_entry COMMAND theme_generate_entry_tests)

    # The theme source build (spike #662, ADR-064 item 6): a role-token source compiles to plain
    # CSS custom properties inside `@layer`, and the engine's own cascade resolves the result in
    # both schemes. Registered here for the same reason as the lanes above.
    add_executable(theme_source_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/theme_source_tests.cpp)
    target_link_libraries(theme_source_tests PRIVATE tessera_style)
    target_compile_definitions(theme_source_tests PRIVATE
        TESSERA_THEME_SOURCE_FIXTURE="${PROJECT_SOURCE_DIR}/tests/fixtures/themes/spike-instrument.theme.json")
    add_test(NAME theme_source COMMAND theme_source_tests)

    # CLI contract: --seed writes the asset and is byte-deterministic, --check accepts it and
    # rejects a doctored copy, an invalid seed and an invalid id prefix exit non-zero, and the
    # shipped Instrument asset passes the same lint.
    add_test(NAME theme_cli
        COMMAND ${CMAKE_COMMAND}
            -DTOOL=$<TARGET_FILE:tessera_theme>
            -DOUT=${CMAKE_CURRENT_BINARY_DIR}/theme_cli_out
            -DGOLDEN=${PROJECT_SOURCE_DIR}/tests/golden/theme
            -DINSTRUMENT=${PROJECT_SOURCE_DIR}/packages/tessera-ui/themes/instrument.theme.json
            -P ${PROJECT_SOURCE_DIR}/tools/theme/run_cli_tests.cmake)
endif()
