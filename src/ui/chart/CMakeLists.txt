# SPDX-License-Identifier: MIT

# Path-drawn chart components (issue #184, docs/specs/chart-line-v1.md): min/max decimation, the
# Sparkline raster and the streaming Line raster. They draw through the path seam, never a
# third-party rasterizer type, so the library needs only tessera_path. The retained box chart node
# (chart_node.hpp) stays header-only.
add_library(tessera_chart STATIC
    chart_decimate.cpp
    chart_pie.cpp
    chart_probe.cpp
    chart_raster.cpp
    chart_surface.cpp
    line_chart.cpp
    sparkline.cpp)

target_include_directories(tessera_chart PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_chart PUBLIC cxx_std_23)

target_link_libraries(tessera_chart PUBLIC tessera_path tessera_rhi)

# Frame-loop host (#1097). A separate target so tessera_chart keeps no scene dependency.
add_library(tessera_chart_host STATIC chart_surface_host.cpp)
target_include_directories(tessera_chart_host PUBLIC ${PROJECT_SOURCE_DIR}/include)
target_compile_features(tessera_chart_host PUBLIC cxx_std_23)
target_link_libraries(tessera_chart_host PUBLIC tessera_chart tessera_scene)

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
    add_executable(chart_probe_tests ${'$'}{PROJECT_SOURCE_DIR}/tests/unit/chart_probe_tests.cpp)
    target_link_libraries(chart_probe_tests PRIVATE tessera_chart)
    add_test(NAME chart_probe COMMAND chart_probe_tests)

    # ChartSurface (#1082): band uploads, invalidation, device-loss recreation, accessibility.
    add_executable(chart_surface_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/chart_surface_tests.cpp)
    target_include_directories(chart_surface_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(chart_surface_tests PRIVATE tessera_chart tessera_rhi_null)
    add_test(NAME chart_surface COMMAND chart_surface_tests)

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
    target_link_libraries(chart_surface_host_inpass_tests PRIVATE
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
    if (TARGET tessera_rhi_vulkan)
        target_link_libraries(chart_line_golden_tests PRIVATE tessera_rhi_vulkan tessera_paint)
        target_compile_definitions(chart_line_golden_tests PRIVATE TESSERA_TEST_HAS_VULKAN)
    endif()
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
    target_link_libraries(chart_area_golden_tests PRIVATE
        tessera_chart tessera_chart_host tessera_gpu tessera_golden tessera_stb)
    if (TARGET tessera_rhi_vulkan)
        target_link_libraries(chart_area_golden_tests PRIVATE tessera_rhi_vulkan tessera_paint)
        target_compile_definitions(chart_area_golden_tests PRIVATE TESSERA_TEST_HAS_VULKAN)
    endif()
    add_test(NAME chart_area_golden COMMAND chart_area_golden_tests)
    if (NOT TESSERA_ENABLE_THORVG)
        set_tests_properties(chart_area_golden PROPERTIES
            SKIP_REGULAR_EXPRESSION "chart-area-golden: skipped")
    endif()
endif()
