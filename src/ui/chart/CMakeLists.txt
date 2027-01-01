# SPDX-License-Identifier: MIT

# Path-drawn chart components (issue #184, docs/specs/chart-line-v1.md): min/max decimation, the
# Sparkline raster and the streaming Line raster. They draw through the path seam, never a
# third-party rasterizer type, so the library needs only tessera_path. The retained box chart node
# (chart_node.hpp) stays header-only.
add_library(tessera_chart STATIC
    chart_bar_layout.cpp
    chart_curve.cpp
    chart_brush.cpp
    chart_decimate.cpp
    chart_gradient.cpp
    chart_interaction.cpp
    chart_interaction_overlay.cpp
    chart_interaction_zoom.cpp
    chart_boxplot.cpp
    chart_heatmap.cpp
    chart_matrix_common.cpp
    chart_matrix_draw.cpp
    chart_matrix_raster.cpp
    chart_matrix_scene.cpp
    chart_matrix_scene_glyph.cpp
    chart_matrix_scene_grid.cpp
    chart_matrix_text.cpp
    chart_range_area.cpp
    chart_range_bar.cpp
    chart_treemap.cpp
    chart_keynav.cpp
    chart_layout_probe.cpp
    chart_map_arc.cpp
    chart_map_build.cpp
    chart_map_draw.cpp
    chart_map_draw_chrome.cpp
    chart_map_export.cpp
    chart_map_pack.cpp
    chart_map_raster.cpp
    chart_map_raster_input.cpp
    chart_map_scene.cpp
    chart_map_scene_chrome.cpp
    chart_map_scene_flow.cpp
    chart_map_surface.cpp
    chart_map_text.cpp
    chart_map_choropleth.cpp
    chart_map_cluster.cpp
    chart_map_drill.cpp
    chart_map_geo.cpp
    chart_map_hex.cpp
    chart_map_projection.cpp
    chart_legend.cpp
    chart_options.cpp
    chart_overlay.cpp
    chart_overlay_tooltip.cpp
    chart_pattern.cpp
    chart_pattern_region.cpp
    chart_pie.cpp
    chart_record.cpp
    chart_sankey.cpp
    chart_sankey_place.cpp
    chart_sankey_raster.cpp
    chart_sankey_surface.cpp
    chart_sankey_text.cpp
    chart_sankey_ribbon.cpp
    chart_sankey_tween.cpp
    chart_probe.cpp
    chart_raster.cpp
    chart_scale.cpp
    chart_scatter_layout.cpp
    chart_shape.cpp
    chart_time_axis.cpp
    chart_time_input.cpp
    chart_time_view.cpp
    chart_surface.cpp
    chart_surface_sources.cpp
    chart_tooltip.cpp
    chart_viewport.cpp
    chart_window.cpp
    chart_text_axis.cpp
    companion_text.cpp
    chart_text_draw.cpp
    chart_text_format.cpp
    chart_text_layout.cpp
    chart_tree_edge.cpp
    chart_tree_layout.cpp
    gantt_calendar.cpp
    gantt_draw.cpp
    gantt_edit.cpp
    gantt_graph.cpp
    gantt_layout.cpp
    gantt_model.cpp
    gantt_raster.cpp
    gantt_route.cpp
    gantt_text.cpp
    gantt_timeline.cpp
    line_chart.cpp
    options_chart.cpp
    options_chart_animation.cpp
    options_chart_describe.cpp
    options_chart_line.cpp
    options_chart_scene.cpp
    options_chart_style.cpp
    options_chart_text.cpp
    pie_chart.cpp
    chart_polar_draw.cpp
    chart_polar_layout.cpp
    chart_polar_marks.cpp
    chart_polar_options.cpp
    chart_polar_surface.cpp
    chart_polar_stack.cpp
    chart_polar_text.cpp
    polar_chart.cpp
    polar_chart_text.cpp
    sankey_chart.cpp
    sankey_chart_spec.cpp
    sparkline.cpp
    tree_chart_text.cpp
    stock_calendar.cpp
    stock_candles.cpp
    stock_chart.cpp
    stock_chart_scene.cpp
    stock_chart_shapes.cpp
    stock_chart_spec.cpp
    stock_chart_text.cpp
    stock_indicators.cpp
    stock_readout.cpp)

target_include_directories(tessera_chart PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_chart PUBLIC cxx_std_23)

# tessera_chart_tween: the options chart owns a ChartTween (defined below; CMake resolves it late).
target_link_libraries(tessera_chart PUBLIC tessera_path tessera_rhi tessera_chart_tween tessera_time)
# Axes and composition (docs/design/chart-axes-composition.md): log, reversed and opposite axes, mixed
# series, the axis rescale tween, the axis crosshair, synced charts and the brush chart.
target_sources(tessera_chart PRIVATE
    chart_axis.cpp
    chart_axis_tween.cpp
    chart_composed.cpp
    chart_overlay_axis.cpp
    chart_sync.cpp
    options_chart_composed.cpp
    options_chart_composed_shapes.cpp
    options_chart_composed_text.cpp)

# States, annotations, empty states, responsive rules, the update API and their options-chart wiring
# (docs/design/chart-states.md, chart-annotations.md, chart-responsive.md, chart-update-api.md).
target_sources(tessera_chart PRIVATE
    chart_annotation_image.cpp
    chart_annotation_layout.cpp
    chart_empty_state.cpp
    chart_export.cpp
    chart_options_extra.cpp
    chart_responsive.cpp
    chart_states.cpp
    chart_update.cpp
    options_chart_empty.cpp
    options_chart_incremental_extents.cpp
    options_chart_incremental_scene.cpp
    options_chart_interact.cpp
    options_chart_line_anim.cpp)

# PNG export of an options chart (chart_export_png.hpp): needs the harness image codec, so it is its
# own library and tessera_chart stays codec-free.
add_library(tessera_chart_export_png STATIC chart_export_png.cpp)
target_include_directories(tessera_chart_export_png PUBLIC ${PROJECT_SOURCE_DIR}/include)
target_compile_features(tessera_chart_export_png PUBLIC cxx_std_23)
target_link_libraries(tessera_chart_export_png PUBLIC tessera_chart tessera_harness_image)

# The text engine's ChartTextBackend (docs/design/chart-text.md): HarfBuzz shaping and FreeType glyphs.
# Separate so tessera_chart keeps no text dependency.
add_library(tessera_chart_text STATIC chart_text_font.cpp)
target_include_directories(tessera_chart_text PUBLIC ${PROJECT_SOURCE_DIR}/include)
target_compile_features(tessera_chart_text PUBLIC cxx_std_23)
target_link_libraries(tessera_chart_text PUBLIC tessera_chart tessera_text)

# Frame-loop host (#1097). A separate target so tessera_chart keeps no scene dependency.
add_library(tessera_chart_host STATIC chart_surface_host.cpp chart_surface_host_input.cpp)
target_include_directories(tessera_chart_host PUBLIC ${PROJECT_SOURCE_DIR}/include)
target_compile_features(tessera_chart_host PUBLIC cxx_std_23)
target_link_libraries(tessera_chart_host PUBLIC tessera_chart tessera_scene)

# Chart animation (docs/design/chart-apexcharts-parity.md section 3): a pure tween unit over layout
# records, driven by an explicit elapsed time. Separate from tessera_chart so the raster library
# keeps no style/animation dependency; the loop bridge is a second target like
# tessera_animation_loop.
add_library(tessera_chart_tween STATIC chart_tween.cpp)
target_include_directories(tessera_chart_tween PUBLIC ${PROJECT_SOURCE_DIR}/include)
target_compile_features(tessera_chart_tween PUBLIC cxx_std_23)
target_link_libraries(tessera_chart_tween PUBLIC tessera_path tessera_rhi tessera_easing)

# TreeChart (docs/design/chart-companion-types.md section 3): the scene component over the pure
# layout and edge units. A separate target so tessera_chart keeps no scene dependency.
add_library(tessera_chart_tree STATIC tree_chart.cpp tree_chart_input.cpp)
target_include_directories(tessera_chart_tree PUBLIC ${PROJECT_SOURCE_DIR}/include)
target_compile_features(tessera_chart_tree PUBLIC cxx_std_23)
target_link_libraries(tessera_chart_tree PUBLIC tessera_chart tessera_chart_tween tessera_scene
    tessera_style_stylesheet)

add_library(tessera_chart_tween_loop STATIC chart_tween_bridge.cpp)
target_include_directories(tessera_chart_tween_loop PUBLIC ${PROJECT_SOURCE_DIR}/include)
target_compile_features(tessera_chart_tween_loop PUBLIC cxx_std_23)
target_link_libraries(tessera_chart_tween_loop PUBLIC tessera_chart tessera_chart_tween tessera_runtime)

if (TESSERA_BUILD_TESTS)
    # This directory is added before the top-level enable_testing(); without it none of the chart
    # tests below were registered with ctest.
    enable_testing()
    # Decimation, the Line column-ring cache, the Sparkline and the allocation budget (#184). The
    # allocation file replaces the global operator new/delete, so it shares one executable with the
    # logic tests only through tessera_allow_allocator_override.
    add_executable(chart_line_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/chart_line_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/chart_line_allocation.cpp)
    target_include_directories(chart_line_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(chart_line_tests PRIVATE tessera_chart tessera_rhi_null)
    tessera_allow_allocator_override(chart_line_tests)
    add_test(NAME chart_line COMMAND chart_line_tests)

    # Pie/Donut geometry (#1076): angles, cubic-arc paths (area-checked), hit test.
    add_executable(chart_pie_tests ${PROJECT_SOURCE_DIR}/tests/unit/chart_pie_tests.cpp)
    target_link_libraries(chart_pie_tests PRIVATE tessera_chart)
    add_test(NAME chart_pie COMMAND chart_pie_tests)

    # Probing (#1128): nearest sample, pie label anchor, auto-fit y.
    add_executable(chart_probe_tests ${PROJECT_SOURCE_DIR}/tests/unit/chart_probe_tests.cpp)
    target_link_libraries(chart_probe_tests PRIVATE tessera_chart)
    add_test(NAME chart_probe COMMAND chart_probe_tests)

    # ChartSurface (#1082): band uploads, invalidation, device-loss recreation, accessibility.
    add_executable(chart_surface_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/chart_surface_tests.cpp)
    target_include_directories(chart_surface_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(chart_surface_tests PRIVATE tessera_chart tessera_rhi_null)
    add_test(NAME chart_surface COMMAND chart_surface_tests)

    # Pie and Donut raster and surface (#1076).
    add_executable(chart_pie_surface_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/chart_pie_surface_tests.cpp)
    target_include_directories(chart_pie_surface_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(chart_pie_surface_tests PRIVATE tessera_chart tessera_rhi_null)
    add_test(NAME chart_pie_surface COMMAND chart_pie_surface_tests)

    # Scene hookup (#1086): draw_texture quads, accessibility-tree mapping, device-loss restore.
    add_executable(chart_surface_scene_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/chart_surface_scene_tests.cpp)
    target_include_directories(chart_surface_scene_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(chart_surface_scene_tests PRIVATE
        tessera_chart tessera_rhi_null tessera_accessibility tessera_scene)
    add_test(NAME chart_surface_scene COMMAND chart_surface_scene_tests)

    # Host (#1097): per-tick update, damage, throttled accessibility, device-loss restore.
    add_executable(chart_surface_host_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/chart_surface_host_tests.cpp)
    target_include_directories(chart_surface_host_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(chart_surface_host_tests PRIVATE
        tessera_chart_host tessera_rhi_null tessera_accessibility)
    add_test(NAME chart_surface_host COMMAND chart_surface_host_tests)

    # In-pass route (#1112): the host as a NodePaintHook under paint_scene, with the caches.
    add_executable(chart_surface_host_inpass_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/chart_surface_host_inpass_tests.cpp)
    target_include_directories(chart_surface_host_inpass_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(chart_surface_host_inpass_tests PRIVATE tessera_style_assign
        tessera_chart_host tessera_paint tessera_rhi_null tessera_accessibility)
    add_test(NAME chart_surface_host_inpass COMMAND chart_surface_host_inpass_tests)

    # Sparkline and Line pixels through ThorVG: band exactness, determinism, goldens and the
    # band-uploaded texture on Vulkan (lavapipe). Skips cleanly when ThorVG is compiled out.
    add_executable(chart_line_golden_tests
        ${PROJECT_SOURCE_DIR}/tests/gpu/chart_line_golden_tests.cpp)
    target_include_directories(chart_line_golden_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_compile_definitions(chart_line_golden_tests PRIVATE
        TESSERA_CHART_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/baseline/chart_line")
    target_link_libraries(chart_line_golden_tests PRIVATE
        tessera_chart tessera_chart_host tessera_gpu tessera_golden tessera_stb)
    add_test(NAME chart_line_golden COMMAND chart_line_golden_tests)
    if (NOT TESSERA_ENABLE_THORVG)
        set_tests_properties(chart_line_golden PROPERTIES
            SKIP_REGULAR_EXPRESSION "chart-line-golden: skipped")
    endif()

    # Area chart (#1110) and in-pass chart ordering (#1112): ThorVG exactness, golden, lavapipe.
    add_executable(chart_area_golden_tests
        ${PROJECT_SOURCE_DIR}/tests/gpu/chart_area_golden_tests.cpp)
    target_include_directories(chart_area_golden_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_compile_definitions(chart_area_golden_tests PRIVATE
        TESSERA_CHART_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/baseline/chart_line")
    target_link_libraries(chart_area_golden_tests PRIVATE tessera_style_assign
        tessera_chart tessera_chart_host tessera_gpu tessera_golden tessera_stb)
    add_test(NAME chart_area_golden COMMAND chart_area_golden_tests)

    # Pie and Donut pixels (#1076): analytic colours, determinism, ThorVG golden.
    add_executable(chart_pie_golden_tests
        ${PROJECT_SOURCE_DIR}/tests/gpu/chart_pie_golden_tests.cpp)
    target_include_directories(chart_pie_golden_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_compile_definitions(chart_pie_golden_tests PRIVATE
        TESSERA_PIE_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/baseline/chart_pie")
    target_link_libraries(chart_pie_golden_tests PRIVATE tessera_chart tessera_golden tessera_stb)
    add_test(NAME chart_pie_golden COMMAND chart_pie_golden_tests)
    set_tests_properties(chart_pie_golden PROPERTIES
        SKIP_REGULAR_EXPRESSION "chart-pie-golden: skipped")

    # Sankey pixels: analytic colours, determinism, ThorVG golden. Regenerate:
    # `chart_sankey_golden_tests --update-goldens` on the reference host.
    add_executable(chart_sankey_golden_tests
        ${PROJECT_SOURCE_DIR}/tests/gpu/chart_sankey_golden_tests.cpp)
    target_include_directories(chart_sankey_golden_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_compile_definitions(chart_sankey_golden_tests PRIVATE
        TESSERA_SANKEY_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/baseline/chart_sankey")
    target_link_libraries(chart_sankey_golden_tests PRIVATE tessera_chart tessera_golden tessera_stb)
    add_test(NAME chart_sankey_golden COMMAND chart_sankey_golden_tests)
    set_tests_properties(chart_sankey_golden PROPERTIES
        SKIP_REGULAR_EXPRESSION "chart-sankey-golden: skipped")

    # Options-object chart pixels (bars, scatter, bubble): analytic colours, determinism, ThorVG
    # goldens and the hosted Vulkan (lavapipe) equality. Regenerate: `chart_options_golden_tests
    # --update-goldens` on the reference host.
    add_executable(chart_options_golden_tests
        ${PROJECT_SOURCE_DIR}/tests/gpu/chart_options_golden_tests.cpp)
    target_include_directories(chart_options_golden_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_compile_definitions(chart_options_golden_tests PRIVATE
        TESSERA_CHART_OPTIONS_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/baseline/chart_options")
    target_link_libraries(chart_options_golden_tests PRIVATE tessera_style_assign
        tessera_chart tessera_chart_host tessera_gpu tessera_golden tessera_stb)
    add_test(NAME chart_options_golden COMMAND chart_options_golden_tests)
    set_tests_properties(chart_options_golden PROPERTIES
        SKIP_REGULAR_EXPRESSION "chart-options-golden: skipped")

    # Pie, line and area animation contact sheets (parity doc section 3): ThorVG goldens at fixed
    # instants, finished cell equal to the static render. Regenerate: `chart_anim_golden_tests
    # --update-goldens` on the reference host.
    add_executable(chart_anim_golden_tests
        ${PROJECT_SOURCE_DIR}/tests/gpu/chart_anim_golden_tests.cpp)
    target_include_directories(chart_anim_golden_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_compile_definitions(chart_anim_golden_tests PRIVATE
        TESSERA_CHART_ANIM_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/baseline/chart_anim")
    target_link_libraries(chart_anim_golden_tests PRIVATE tessera_chart tessera_golden tessera_stb)
    add_test(NAME chart_anim_golden COMMAND chart_anim_golden_tests)
    set_tests_properties(chart_anim_golden PROPERTIES
        SKIP_REGULAR_EXPRESSION "chart-anim-golden: skipped")

    # Fill, stroke and pattern pixels of the options chart: analytic checks, determinism, ThorVG
    # goldens and the hosted Vulkan (lavapipe) equality. Regenerate:
    # `chart_options_fill_golden_tests --update-goldens` on the reference host.
    add_executable(chart_options_fill_golden_tests
        ${PROJECT_SOURCE_DIR}/tests/gpu/chart_options_fill_golden_tests.cpp)
    target_include_directories(chart_options_fill_golden_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_compile_definitions(chart_options_fill_golden_tests PRIVATE
        TESSERA_CHART_FILL_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/baseline/chart_options_fill")
    target_link_libraries(chart_options_fill_golden_tests PRIVATE tessera_style_assign
        tessera_chart tessera_chart_host tessera_gpu tessera_golden tessera_stb)
    add_test(NAME chart_options_fill_golden COMMAND chart_options_fill_golden_tests)
    set_tests_properties(chart_options_fill_golden PROPERTIES
        SKIP_REGULAR_EXPRESSION "chart-options-fill-golden: skipped")

    # Text on the options chart (docs/design/chart-text.md): pixels through ThorVG and the real font,
    # analytic ink checks, determinism and goldens in tests/golden/baseline/chart_text/. Regenerate:
    # `chart_text_golden_tests --update-goldens` on the reference host.
    add_executable(chart_text_golden_tests
        ${PROJECT_SOURCE_DIR}/tests/gpu/chart_text_golden_tests.cpp)
    target_include_directories(chart_text_golden_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_compile_definitions(chart_text_golden_tests PRIVATE
        TESSERA_CHART_TEXT_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/baseline/chart_text"
        TESSERA_CHART_TEXT_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(chart_text_golden_tests PRIVATE
        tessera_chart tessera_chart_text tessera_golden tessera_stb)
    add_test(NAME chart_text_golden COMMAND chart_text_golden_tests)
    set_tests_properties(chart_text_golden PROPERTIES
        SKIP_REGULAR_EXPRESSION "chart-text-golden: skipped")
    # The interaction overlay (docs/design/chart-interaction.md section 8): tooltip, crosshair,
    # markers, legend toggles, brush and reset button, light and dark, through ThorVG and the real
    # font. Goldens in tests/golden/baseline/chart_overlay/. Regenerate:
    # `chart_overlay_golden_tests --update-goldens` on the reference host.
    add_executable(chart_overlay_golden_tests
        ${PROJECT_SOURCE_DIR}/tests/gpu/chart_overlay_golden_tests.cpp)
    target_include_directories(chart_overlay_golden_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_compile_definitions(chart_overlay_golden_tests PRIVATE
        TESSERA_CHART_OVERLAY_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/baseline/chart_overlay"
        TESSERA_CHART_TEXT_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(chart_overlay_golden_tests PRIVATE
        tessera_chart tessera_chart_text tessera_golden tessera_stb)
    add_test(NAME chart_overlay_golden COMMAND chart_overlay_golden_tests)
    set_tests_properties(chart_overlay_golden PROPERTIES
        SKIP_REGULAR_EXPRESSION "chart-overlay-golden: skipped")

    # Polar charts (radialBar, gauge, polarArea, radar, funnel, pyramid): light and dark, fills, RTL,
    # the grow animation at fixed instants and hover tooltips through ThorVG and the real font.
    # Goldens in tests/golden/baseline/chart_polar/. Regenerate:
    # `chart_polar_golden_tests --update-goldens` on the reference host.
    add_executable(chart_polar_golden_tests
        ${PROJECT_SOURCE_DIR}/tests/gpu/chart_polar_golden_tests.cpp)
    target_include_directories(chart_polar_golden_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_compile_definitions(chart_polar_golden_tests PRIVATE
        TESSERA_CHART_POLAR_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/baseline/chart_polar"
        TESSERA_CHART_TEXT_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(chart_polar_golden_tests PRIVATE
        tessera_chart tessera_chart_text tessera_golden tessera_stb)
    add_test(NAME chart_polar_golden COMMAND chart_polar_golden_tests)
    set_tests_properties(chart_polar_golden PROPERTIES
        SKIP_REGULAR_EXPRESSION "chart-polar-golden: skipped")
    # Hover and selection states, annotations, no-data and loading states, responsive rules, the
    # animated options line and the spring easing: lavapipe-free CPU goldens with the real font in
    # tests/golden/baseline/chart_states/. Regenerate: `chart_states_golden_tests --update-goldens`
    # on the reference host.
    add_executable(chart_states_golden_tests
        ${PROJECT_SOURCE_DIR}/tests/gpu/chart_states_golden_tests.cpp)
    target_include_directories(chart_states_golden_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_compile_definitions(chart_states_golden_tests PRIVATE
        TESSERA_CHART_STATES_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/baseline/chart_states"
        TESSERA_CHART_TEXT_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(chart_states_golden_tests PRIVATE
        tessera_chart tessera_chart_text tessera_golden tessera_stb)
    add_test(NAME chart_states_golden COMMAND chart_states_golden_tests)
    set_tests_properties(chart_states_golden PROPERTIES
        SKIP_REGULAR_EXPRESSION "chart-states-golden: skipped")

    # Companion chart text (StockChart, GanttChart, TreeChart, SankeyChart labels and readouts):
    # analytic ink checks, determinism and ThorVG goldens with the real font in
    # tests/golden/baseline/chart_companion_text/. Regenerate: `chart_companion_text_golden_tests
    # --update-goldens` on the reference host.
    add_executable(chart_companion_text_golden_tests
        ${PROJECT_SOURCE_DIR}/tests/gpu/chart_companion_text_golden_tests.cpp)
    target_include_directories(chart_companion_text_golden_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_compile_definitions(chart_companion_text_golden_tests PRIVATE
        TESSERA_COMPANION_TEXT_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/baseline/chart_companion_text"
        TESSERA_CHART_TEXT_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(chart_companion_text_golden_tests PRIVATE
        tessera_chart tessera_chart_text tessera_golden tessera_stb)
    add_test(NAME chart_companion_text_golden COMMAND chart_companion_text_golden_tests)
    set_tests_properties(chart_companion_text_golden PROPERTIES
        SKIP_REGULAR_EXPRESSION "chart-companion-text-golden: skipped")
    # Matrix chart group pixels (heatmap, treemap, box plot, range bar, range area, timeline): analytic
    # colours, determinism and ThorVG goldens with the real font in tests/golden/baseline/chart_matrix/.
    # Regenerate: `chart_matrix_golden_tests --update-goldens` on the reference host.
    add_executable(chart_matrix_golden_tests
        ${PROJECT_SOURCE_DIR}/tests/gpu/chart_matrix_golden_tests.cpp)
    target_compile_definitions(chart_matrix_golden_tests PRIVATE
        TESSERA_MATRIX_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/baseline/chart_matrix"
        TESSERA_CHART_TEXT_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(chart_matrix_golden_tests PRIVATE
        tessera_chart tessera_chart_text tessera_golden tessera_stb)
    add_test(NAME chart_matrix_golden COMMAND chart_matrix_golden_tests)
    set_tests_properties(chart_matrix_golden PROPERTIES
        SKIP_REGULAR_EXPRESSION "chart-matrix-golden: skipped")
    # Map chart family pixels (choropleth, bubble, hex and pixel tile maps, arcs, drilldown, states):
    # analytic colours, determinism and ThorVG goldens with the real font in
    # tests/golden/baseline/chart_map/. Regenerate: `chart_map_golden_tests --update-goldens` on the
    # reference host.
    add_executable(chart_map_golden_tests
        ${PROJECT_SOURCE_DIR}/tests/gpu/chart_map_golden_tests.cpp)
    target_compile_definitions(chart_map_golden_tests PRIVATE
        TESSERA_MAP_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/baseline/chart_map"
        TESSERA_CHART_TEXT_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(chart_map_golden_tests PRIVATE
        tessera_chart tessera_chart_text tessera_golden tessera_stb)
    add_test(NAME chart_map_golden COMMAND chart_map_golden_tests)
    set_tests_properties(chart_map_golden PROPERTIES
        SKIP_REGULAR_EXPRESSION "chart-map-golden: skipped")
    # StockChart pixels (candles, OHLC, volume, indicator panes, log and business-time axes):
    # analytic checks, determinism, the streamed-equals-final check and ThorVG goldens.
    # Regenerate: `stock_chart_golden_tests --update-goldens` on the reference host.
    add_executable(stock_chart_golden_tests
        ${PROJECT_SOURCE_DIR}/tests/gpu/stock_chart_golden_tests.cpp)
    target_compile_definitions(stock_chart_golden_tests PRIVATE
        TESSERA_STOCK_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/baseline/stock_chart")
    target_link_libraries(stock_chart_golden_tests PRIVATE tessera_chart tessera_golden tessera_stb)
    add_test(NAME stock_chart_golden COMMAND stock_chart_golden_tests)
    set_tests_properties(stock_chart_golden PROPERTIES
        SKIP_REGULAR_EXPRESSION "stock-chart-golden: skipped")
    # Gantt pixels (docs/design/chart-companion-types.md section 4): analytic colors, determinism and
    # ThorVG goldens in tests/golden/baseline/gantt/. Regenerate: `gantt_golden_tests
    # --update-goldens` on the reference host.
    add_executable(gantt_golden_tests
        ${PROJECT_SOURCE_DIR}/tests/gpu/gantt_golden_tests.cpp)
    target_include_directories(gantt_golden_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_compile_definitions(gantt_golden_tests PRIVATE
        TESSERA_GANTT_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/baseline/gantt")
    target_link_libraries(gantt_golden_tests PRIVATE tessera_chart tessera_golden tessera_stb)
    add_test(NAME gantt_golden COMMAND gantt_golden_tests)
    set_tests_properties(gantt_golden PROPERTIES SKIP_REGULAR_EXPRESSION "gantt-golden: skipped")

    # The ChartSurface-hosted streaming dashboard (#1111, #1117): lavapipe goldens in
    # tests/golden/baseline/stream_dashboard_hosted/. Regenerate: `hosted_dashboard_golden_tests
    # --update-goldens` on the reference host.
    add_executable(hosted_dashboard_golden_tests
        ${PROJECT_SOURCE_DIR}/tests/gpu/hosted_dashboard_golden_tests.cpp)
    target_compile_definitions(hosted_dashboard_golden_tests PRIVATE
        TESSERA_HOSTED_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/baseline/stream_dashboard_hosted")
    target_link_libraries(hosted_dashboard_golden_tests PRIVATE tessera_style_assign
        tessera_stream_dashboard_hosted tessera_golden tessera_stb tessera_gpu)
    add_test(NAME hosted_dashboard_golden COMMAND hosted_dashboard_golden_tests)
    set_tests_properties(hosted_dashboard_golden PROPERTIES
        SKIP_REGULAR_EXPRESSION "hosted-dashboard-golden: skipped")
    if (NOT TESSERA_ENABLE_THORVG)
        set_tests_properties(chart_area_golden PROPERTIES
            SKIP_REGULAR_EXPRESSION "chart-area-golden: skipped")
    endif()
    # Axes and composition pixels (log, reversed, opposite and multiple axes, mixed series, per-point
    # colours, monochrome, the rescale and reveal animation, synced charts and the brush chart): ThorVG
    # goldens with the real font in tests/golden/baseline/chart_axes/. Regenerate:
    # `chart_axes_golden_tests --update-goldens` on the reference host.
    add_executable(chart_axes_golden_tests
        ${PROJECT_SOURCE_DIR}/tests/gpu/chart_axes_golden_tests.cpp)
    target_include_directories(chart_axes_golden_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_compile_definitions(chart_axes_golden_tests PRIVATE
        TESSERA_CHART_AXES_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/baseline/chart_axes"
        TESSERA_CHART_TEXT_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(chart_axes_golden_tests PRIVATE
        tessera_chart tessera_chart_text tessera_golden tessera_stb)
    add_test(NAME chart_axes_golden COMMAND chart_axes_golden_tests)
    set_tests_properties(chart_axes_golden PROPERTIES
        SKIP_REGULAR_EXPRESSION "chart-axes-golden: skipped")
    # The Vulkan (lavapipe) halves of the golden tests. tessera_rhi_vulkan is created by a directory
    # added AFTER this one, so `if (TARGET tessera_rhi_vulkan)` here was always false and those
    # halves were never compiled; the deferred call runs once the whole tree is configured.
    function(tessera_chart_link_vulkan_tests)
        if (TARGET tessera_rhi_vulkan)
            foreach (test chart_line_golden_tests chart_area_golden_tests hosted_dashboard_golden_tests
                         chart_options_golden_tests chart_options_fill_golden_tests)
                target_link_libraries(${test} PRIVATE tessera_rhi_vulkan tessera_paint)
                target_compile_definitions(${test} PRIVATE TESSERA_TEST_HAS_VULKAN)
            endforeach()
        endif()
    endfunction()
    cmake_language(DEFER DIRECTORY "${PROJECT_SOURCE_DIR}" CALL tessera_chart_link_vulkan_tests)
endif()
