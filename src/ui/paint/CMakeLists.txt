# SPDX-License-Identifier: MIT

add_library(tessera_paint STATIC
    background_layer_cache.cpp
    paint_box.cpp
    paint_cache.cpp
    paint_cache_recorder.cpp
    paint_cache_walk.cpp
    paint_cache_replay.cpp
    paint_node_parts.cpp
    paint_table_borders.cpp
    paint_canvas.cpp
    paint_filter.cpp
    layer_promotion.cpp
    paint_layer_retention.cpp
    paint_pass.cpp
    paint_scene_depth.cpp
    paint_scene_entry.cpp
    paint_image.cpp
    image_load.cpp
    # Off-thread raster decode for paint sinks (issue #1859): bounded, cancellable, dedup'd.
    async_image_decode.cpp
    image_media.cpp
    paint_payloads.cpp
    paint_filter_values.cpp
    paint_geometry.cpp
    paint_properties.cpp
    paint_clip_path.cpp
    clip_path.cpp
    paint_shadow.cpp
    paint_sinks.cpp
    # Raster-image draws of the GPU sink: source chain, network pending state, placeholder (#1300).
    paint_sink_image.cpp
    remote_image_binding.cpp
    # Gradient fills of the GPU sink: one quad per layer, banded fallback (ADR-076).
    paint_sink_gradient.cpp
    paint_text.cpp
    paint_text_decoration.cpp
    paint_list_marker.cpp
    list_marker_inside.cpp
    paint_text_flex.cpp
    paint_text_metrics.cpp
    paint_outline.cpp
    paint_overscroll.cpp
    paint_scrollbar.cpp
    paint_selection.cpp
    paint_text_rules.cpp
    paint_text_runs.cpp
    paint_text_shadow.cpp
    paint_text_spans.cpp
    text_field_geometry.cpp
    scene_style_sync.cpp
    subtree_paint_cache.cpp
    paint_gradient.cpp
    paint_mask.cpp
    paint_background_geometry.cpp
    paint_gradient_layers.cpp
    paint_mask_tiles.cpp
    paint_vector.cpp
    text_layout_cache.cpp)

target_include_directories(tessera_paint PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_link_libraries(tessera_paint PUBLIC
    tessera_scene
    tessera_style_apply
    tessera_style_computed
    tessera_style_text
    tessera_style_transform
    tessera_style_query
    # `paint_vector.cpp` parses the typed `d` overlay's text through
    # `style::path_data_from_text` (issue #1322); MSVC resolves every symbol inside the static
    # library's own closure, so the definition has to be named here even though the Linux link
    # finds it through the final executable's other libraries.
    tessera_style_values
    tessera_gpu
    tessera_text_render
    tessera_asset_svg
    tessera_asset_image
    tessera_image
    tessera_path)

target_compile_features(tessera_paint PUBLIC cxx_std_23)

# Vector PaintData tests are registered from this subdirectory so the lane does not edit the shared
# tests/unit registry while other lanes are working in it.
if (TESSERA_BUILD_TESTS)
    enable_testing()

    include(${PROJECT_SOURCE_DIR}/cmake/TesseraAssets.cmake)

    add_executable(paint_vector_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/paint_vector_tests.cpp)
    target_link_libraries(paint_vector_tests PRIVATE tessera_style_assign
        tessera_paint
        tessera_rhi_null)
    add_test(NAME paint_vector COMMAND paint_vector_tests)

    add_executable(paint_vector_sink_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/paint_vector_sink_tests.cpp)
    target_link_libraries(paint_vector_sink_tests PRIVATE
        tessera_paint
        tessera_rhi_null)
    add_test(NAME paint_vector_sink COMMAND paint_vector_sink_tests)

    # CSS SVG paint on Path nodes (issue #1883 slice 6): stylesheet -> VectorDraw, cache replay,
    # Batched2DSink override shape derivation/texture key and the no-override byte-identical path.
    add_executable(paint_vector_css_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/paint_vector_css_tests.cpp)
    target_include_directories(paint_vector_css_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(paint_vector_css_tests PRIVATE
        tessera_paint
        tessera_style_stylesheet
        tessera_rhi_null)
    add_test(NAME paint_vector_css COMMAND paint_vector_css_tests)

    # Batched2DSink CSS SVG paint overrides (issue #1883 slice 6), split from paint_vector_css_tests
    # at the file-size budget: override-derived shape paint, override-distinct texture keys and the
    # no-override byte-identical legacy key regression.
    add_executable(paint_vector_override_sink_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/paint_vector_override_sink_tests.cpp)
    target_include_directories(paint_vector_override_sink_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(paint_vector_override_sink_tests PRIVATE
        tessera_paint
        tessera_rhi_null)
    add_test(NAME paint_vector_override_sink COMMAND paint_vector_override_sink_tests)

    # Foreign path draws (issue #1723): the Batched2DSink texture-cache contract, the recorder
    # round-trip and the clipped forward. Null RHI + fake device; Vulkan-free.
    add_executable(paint_path_sink_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/paint_path_sink_tests.cpp)
    target_include_directories(paint_path_sink_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(paint_path_sink_tests PRIVATE
        tessera_paint
        tessera_rhi_null)
    add_test(NAME paint_path_sink COMMAND paint_path_sink_tests)

    # CPU path paint (issue #1723): filled/stroked geometry through the CpuPaintSink with the
    # ThorVG rasterizer; pixel checks on the deterministic canvas, skipped without ThorVG.
    add_executable(paint_path_cpu_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/paint_path_cpu_tests.cpp)
    target_include_directories(paint_path_cpu_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tools/poc/batched2d)
    target_link_libraries(paint_path_cpu_tests PRIVATE
        tessera_paint
        tessera_software
        tessera_path)
    add_test(NAME paint_path_cpu COMMAND paint_path_cpu_tests)

    # Vulkan-free CPU vector golden: embedded SVG assets -> CPU raster -> textured-quad blit,
    # compared against the committed baseline at tolerance 0. Runs on every platform whose build
    # has ThorVG; with ThorVG OFF the scene prints the documented skip line and CTest skips it.
    add_executable(cpu_vector_golden_tests
        ${PROJECT_SOURCE_DIR}/tests/gpu/cpu_vector_golden_tests.cpp)
    target_include_directories(cpu_vector_golden_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tools/poc/batched2d)
    tessera_embed_assets(cpu_vector_golden_tests
        MANIFEST ${PROJECT_SOURCE_DIR}/tests/fixtures/assets/icons.manifest
        NAMESPACE tessera::poc::batched2d::fixtures)
    target_link_libraries(cpu_vector_golden_tests PRIVATE tessera_style_assign
        tessera_paint
        tessera_software
        tessera_path
        tessera_asset_svg
        tessera_golden
        tessera_stb)
    add_test(NAME batched2d_cpu_vector_golden
        COMMAND cpu_vector_golden_tests
            ${PROJECT_SOURCE_DIR}/tests/golden/baseline/batched2d/dashboard_vector_cpu.png)
    if (NOT TESSERA_ENABLE_THORVG)
        set_tests_properties(batched2d_cpu_vector_golden PROPERTIES
            SKIP_REGULAR_EXPRESSION "cpu-vector-golden: skipped")
    endif()

    # Chart nodes (#183, docs/specs/chart-node-v1.md): retained geometry, the damage a rebuild
    # reports, the hybrid immediate hook and the invalidation rules. The chart's paint half emits
    # through ui::paint::PaintSink, which is why its tests are registered from this subdirectory
    # rather than the shared tests/unit registry (same lane-isolation rule as the tests above).
    add_executable(chart_node_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/chart_node_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/chart_node_paint_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/chart_node_allocation.cpp)
    target_link_libraries(chart_node_tests PRIVATE tessera_paint)

    # chart_node_allocation.cpp replaces the global operator new/delete to count allocations; see
    # the helper's comment.
    tessera_allow_allocator_override(chart_node_tests)

    add_test(NAME chart_node COMMAND chart_node_tests)

    # Chart damage on the null RHI: a one-sample append repaints a band, the plan's scissor contains
    # every draw, and the partial frame issues strictly fewer draws than a full repaint.
    add_executable(chart_node_damage_tests
        ${PROJECT_SOURCE_DIR}/tests/gpu/batched2d/chart_node_damage_tests.cpp)
    target_link_libraries(chart_node_damage_tests PRIVATE
        tessera_paint
        tessera_gpu
        tessera_damage
        tessera_rhi_null)
    add_test(NAME chart_node_damage COMMAND chart_node_damage_tests)

    # Chart dirty-only == full-redraw pixel equivalence on the deterministic CPU canvas.
    add_executable(chart_node_equivalence_tests
        ${PROJECT_SOURCE_DIR}/tests/gpu/batched2d/chart_node_equivalence_tests.cpp)
    target_link_libraries(chart_node_equivalence_tests PRIVATE
        tessera_paint
        tessera_software
        tessera_damage)
    add_test(NAME chart_node_equivalence COMMAND chart_node_equivalence_tests)

    # Vulkan-free pixel check of box-shadow through the CPU sink (blur falloff, sharp offset).
    add_executable(paint_shadow_cpu_tests
        ${PROJECT_SOURCE_DIR}/tests/gpu/paint_shadow_cpu_tests.cpp)
    target_include_directories(paint_shadow_cpu_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tools/poc/batched2d)
    target_link_libraries(paint_shadow_cpu_tests PRIVATE tessera_style_assign
        tessera_paint
        tessera_software
        tessera_path
        tessera_asset_svg
        tessera_image
        tessera_asset_image)
    add_test(NAME paint_shadow_cpu COMMAND paint_shadow_cpu_tests)

    # Glass paint pass (issue #244): segmentation at glass nodes, sigma clamp, webkit alias,
    # high-contrast fallback, paint-cache replay and the CPU reference sink's unsupported
    # diagnostic. Vulkan-free, so it runs on every lane.
    add_executable(paint_glass_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/glass_paint_tests.cpp)
    target_include_directories(paint_glass_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tools/poc/batched2d)
    target_link_libraries(paint_glass_tests PRIVATE tessera_style_assign
        tessera_paint
        tessera_software
        tessera_path
        tessera_asset_svg
        tessera_image
        tessera_asset_image)
    add_test(NAME paint_glass COMMAND paint_glass_tests)

    # Collapsed table borders (issue #1066): the table paints the resolved lines after its cells.
    add_executable(table_collapsed_border_paint_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/table_collapsed_border_paint_tests.cpp)
    target_include_directories(table_collapsed_border_paint_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tools/poc/batched2d)
    target_link_libraries(table_collapsed_border_paint_tests PRIVATE tessera_style_assign
        tessera_paint
        tessera_software
        tessera_path
        tessera_asset_svg
        tessera_image
        tessera_asset_image)
    add_test(NAME table_collapsed_border_paint COMMAND table_collapsed_border_paint_tests)

    # Glass damage, idle and diagnostics (glass-v1 sections 7 and 9): 3 sigma dependency region,
    # static glass screen presenting zero frames, non-glass damage unchanged, glass counters.
    add_executable(glass_damage_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/glass_damage_tests.cpp)
    target_link_libraries(glass_damage_tests PRIVATE
        tessera_frame
        tessera_layout
        tessera_paint
        tessera_runtime)
    add_test(NAME glass_damage COMMAND glass_damage_tests)

    # Layer `filter` as its own dependency (offscreen-layers.md section 5d): the node field and
    # subtree flag apart from glass, the halo, the filter damage walk and the cull.
    add_executable(filter_damage_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/filter_damage_tests.cpp)
    target_link_libraries(filter_damage_tests PRIVATE
        tessera_frame
        tessera_layout
        tessera_paint
        tessera_runtime)
    add_test(NAME filter_damage COMMAND filter_damage_tests)

    add_executable(paint_image_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/paint_image_tests.cpp)
    target_include_directories(paint_image_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/src/ui/paint)
    target_link_libraries(paint_image_tests PRIVATE tessera_style_assign
        tessera_paint
        tessera_rhi_null)
    add_test(NAME paint_image COMMAND paint_image_tests)

    # Responsive image source selection and fallback (#1299 decisions 4-5): a pure header, no GPU.
    # Network image sources (#1300): the sink's pending/ready/failed chain and the node binding.
    add_executable(paint_image_remote_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/paint_image_remote_tests.cpp)
    target_include_directories(paint_image_remote_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(paint_image_remote_tests PRIVATE tessera_paint tessera_rhi_null)
    add_test(NAME paint_image_remote COMMAND paint_image_remote_tests)

    # Off-thread raster decode (#1859): non-blocking request, dedup, bounded pending, failure
    # memory, teardown cancellation and the sink's placeholder-then-draw contract. Deterministic
    # through ManualIoExecutor (no thread, no clock).
    add_executable(async_image_decode_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/async_image_decode_tests.cpp)
    target_include_directories(async_image_decode_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(async_image_decode_tests PRIVATE tessera_paint tessera_rhi_null)
    add_test(NAME async_image_decode COMMAND async_image_decode_tests)
    add_executable(remote_image_binding_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/remote_image_binding_tests.cpp)
    target_include_directories(remote_image_binding_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(remote_image_binding_tests PRIVATE tessera_paint)
    add_test(NAME remote_image_binding COMMAND remote_image_binding_tests)

    add_executable(image_source_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/image_source_tests.cpp)
    target_link_libraries(image_source_tests PRIVATE tessera_paint)
    add_test(NAME image_source COMMAND image_source_tests)

    # `<source media>` resolution and its parse cache (#1299 decision 4): select on a breakpoint,
    # a colour-scheme switch, the parse-failure rule, and the cache's hit/miss accounting.
    add_executable(image_media_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/image_media_tests.cpp)
    target_link_libraries(image_media_tests PRIVATE tessera_paint)
    add_test(NAME image_media COMMAND image_media_tests)
    # object-fit placement (issue #1311): the dest box and texture uv for contain/cover/fill/none.
    add_executable(image_fit_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/image_fit_tests.cpp)
    target_link_libraries(image_fit_tests PRIVATE tessera_paint)
    add_test(NAME image_fit COMMAND image_fit_tests)

    # The paint pass feeds the selector the context device scale and hands the whole list to the
    # sink (#1299). Split from paint_image_tests, which is at its file-size budget.
    add_executable(paint_image_sources_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/paint_image_sources_tests.cpp)
    target_include_directories(paint_image_sources_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/src/ui/paint)
    target_link_libraries(paint_image_sources_tests PRIVATE
        tessera_paint
        tessera_style_stylesheet
        tessera_rhi_null)
    add_test(NAME paint_image_sources COMMAND paint_image_sources_tests)

    # Per-node paint cache: byte-identical replay, clean-subtree zero re-record, invalidation matrix,
    # bounds/LRU/byte budgets and determinism. Registered here, not in the shared tests/unit registry,
    # for the same lane-isolation reason as the other paint tests above.
    add_executable(paint_cache_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/paint_cache_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/paint_cache_bounds_tests.cpp)
    target_link_libraries(paint_cache_tests PRIVATE tessera_style_assign tessera_paint)
    add_test(NAME paint_cache COMMAND paint_cache_tests)

    # The per-style `background-image` parse cache (issue #733 item 2): identity keying, the
    # copy-on-write staleness rule, LRU/byte budgets, the bypass, and one parse per style across a
    # whole paint rather than one per node. Registered here for the same lane-isolation reason as
    # the other paint tests.
    add_executable(background_layer_cache_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/background_layer_cache_tests.cpp)
    target_link_libraries(background_layer_cache_tests PRIVATE tessera_style_assign tessera_paint)
    add_test(NAME background_layer_cache COMMAND background_layer_cache_tests)

    # Vulkan-free CPU raster-image golden: embedded PNG -> decode cache -> textured blit, compared
    # against the committed baseline at tolerance 0. JPEG is decode-tested only (cross-compiler IDCT
    # last bits are not a tolerance-0 golden candidate; documented in the image-assets note).
    add_executable(cpu_image_golden_tests
        ${PROJECT_SOURCE_DIR}/tests/gpu/cpu_image_golden_tests.cpp)
    target_include_directories(cpu_image_golden_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tools/poc/batched2d)
    tessera_embed_assets(cpu_image_golden_tests
        MANIFEST ${PROJECT_SOURCE_DIR}/tests/fixtures/assets/images.manifest
        NAMESPACE tessera::poc::batched2d::image_fixtures)
    target_link_libraries(cpu_image_golden_tests PRIVATE tessera_style_assign
        tessera_paint
        tessera_software
        tessera_image
        tessera_asset_image
        tessera_golden
        tessera_stb)
    add_test(NAME batched2d_cpu_image_golden
        COMMAND cpu_image_golden_tests
            ${PROJECT_SOURCE_DIR}/tests/golden/baseline/batched2d/dashboard_image_cpu.png)


    # GPU readback test (embedded asset painted on scene nodes). Registered from this subdirectory
    # for the same shared-registry reason; tessera_rhi_vulkan is defined later in the root but CMake
    # resolves target names at generate time.
    if (TESSERA_BUILD_VULKAN)
        # GPU image readback: embedded PNG painted on scene nodes, validation clean, plus measurements.
        add_executable(paint_image_gpu_tests
            ${PROJECT_SOURCE_DIR}/tests/gpu/text/paint_image_tests.cpp)
        tessera_embed_assets(paint_image_gpu_tests
            MANIFEST ${PROJECT_SOURCE_DIR}/tests/fixtures/assets/images.manifest
            NAMESPACE tessera::ui::paint::paint_image_gpu_fixtures)
        target_link_libraries(paint_image_gpu_tests PRIVATE tessera_style_assign
            tessera_paint
            tessera_image
            tessera_asset_image
            tessera_gpu
            tessera_rhi_vulkan)
        add_test(NAME paint_image_gpu COMMAND paint_image_gpu_tests)
        set_tests_properties(paint_image_gpu PROPERTIES
            FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

        add_executable(paint_vector_gpu_tests
            ${PROJECT_SOURCE_DIR}/tests/gpu/text/paint_vector_tests.cpp)
        tessera_embed_assets(paint_vector_gpu_tests
            MANIFEST ${PROJECT_SOURCE_DIR}/tests/fixtures/assets/icons.manifest
            NAMESPACE tessera::ui::paint::fixtures)
        target_link_libraries(paint_vector_gpu_tests PRIVATE tessera_style_assign
            tessera_paint
            tessera_asset_svg
            tessera_gpu
            tessera_rhi_vulkan)
        add_test(NAME paint_vector_gpu COMMAND paint_vector_gpu_tests)
        set_tests_properties(paint_vector_gpu PROPERTIES
            FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
    endif()
endif()
