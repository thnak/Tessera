# SPDX-License-Identifier: MIT

# tessera_benchmark (issue #241): the GPU-free CPU benchmark. It builds the deterministic
# 12 000-node reference scene, drives the production headless frame path, paints into draw lists
# through the null RHI, and compares median/p95 times against the committed budget
# (tests/golden/perf/cpu_benchmark.txt). No GPU, window, font, network or clock-dependent output.
include(${PROJECT_SOURCE_DIR}/cmake/TesseraAssets.cmake)

add_executable(tessera_benchmark
    tessera_benchmark.cpp
    benchmark_driver.cpp
    benchmark_fixture.cpp
    benchmark_scene.cpp
    benchmark_walk.cpp
    benchmark_budget.cpp
    benchmark_profile.cpp
    benchmark_fixture_profile.cpp
    benchmark_stage_profile.cpp)

# The raster-image fixture bytes are embedded at build time (one small PNG shared by every image
# node), so the benchmark needs no runtime filesystem and no third-party dependency.
tessera_embed_assets(tessera_benchmark
    MANIFEST ${PROJECT_SOURCE_DIR}/tests/fixtures/assets/images.manifest
    NAMESPACE tessera::benchmark::fixtures
    STEM cpu_benchmark)

target_link_libraries(tessera_benchmark PRIVATE
    tessera_app
    tessera_virtual
    tessera_paint
    tessera_gpu
    tessera_rhi_null
    tessera_image
    tessera_asset_image
    tessera_style_stylesheet
    tessera_scene
    tessera_runtime)

# `tessera_benchmark --stage-profile` records the same frames on a real Vulkan device (lavapipe on the
# Linux lane) when the backend is built, so the report can include the synchronous submit time.
if (TARGET tessera_rhi_vulkan)
    target_link_libraries(tessera_benchmark PRIVATE tessera_rhi_vulkan)
    target_compile_definitions(tessera_benchmark PRIVATE TESSERA_BENCHMARK_HAS_VULKAN)
endif()

# #1260: the cost of repainting unchanged text with a shaping face; the scene above runs on the text
# stub. A measurement (needs a font path), not a test.
add_executable(text_paint_probe text_paint_probe.cpp)
target_link_libraries(text_paint_probe PRIVATE tessera_paint tessera_style_properties tessera_scene)
target_compile_features(text_paint_probe PRIVATE cxx_std_23)

# Audit F1 evidence (Campaign P6-part-1): allocations per repaint for each paint text-layout site
# shape with the real shaping path (font path argument, like text_paint_probe). Before/after rows
# for routing the single-line probe, no-wrap fast path, decoration, spans, field geometry and
# list markers through TextLayoutCache. A measurement, not a test: skips without a font.
add_executable(text_repaint_alloc_probe text_repaint_alloc_probe.cpp)
target_link_libraries(text_repaint_alloc_probe PRIVATE tessera_paint tessera_style_properties tessera_scene)
target_compile_features(text_repaint_alloc_probe PRIVATE cxx_std_23)

# Replaces the global operator new/delete to count allocations; see the probe's header comment.
tessera_allow_allocator_override(text_repaint_alloc_probe)

# Campaign Loop P9 (audit R1/R2): does a row-direction container pay the full flex loop when one
# fixed-size child is dirtied, while the column equivalent skips it (third_party/yoga patch 14,
# CleanChildren)? Deterministic counters (visits, keeps) are exact; the us median is trend-only.
# The column control must keep, or the row numbers are uninterpretable. A measurement, not a
# budget: no golden file; the probe exits 77 in Debug builds like cpu_benchmark.
add_executable(row_skip_probe row_skip_probe.cpp)
target_link_libraries(row_skip_probe PRIVATE tessera_yoga)
target_compile_features(row_skip_probe PRIVATE cxx_std_23)
add_test(NAME row_skip_probe COMMAND row_skip_probe)
set_tests_properties(row_skip_probe PROPERTIES LABELS uninstrumented_baseline SKIP_RETURN_CODE 77)

# Issue #200 (held animations): the measurement that justified the change, kept as a guard.
add_executable(held_animation_probe held_animation_probe.cpp)
target_link_libraries(held_animation_probe PRIVATE tessera_app tessera_runtime)
target_compile_features(held_animation_probe PRIVATE cxx_std_23)
add_test(NAME held_animation COMMAND held_animation_probe 100)

# Campaign Phase 1 (backlog P3 evidence gate): the pinned animation-scaling measurement. It drives
# AnimationRuntime directly, so it needs only the animation and runtime libraries. Allocation counts
# are exact per binary; the µs medians are trend-only, so the test asserts nothing about them.
add_executable(animation_scale_probe animation_scale_probe.cpp)
target_link_libraries(animation_scale_probe PRIVATE tessera_animation tessera_runtime)
target_compile_features(animation_scale_probe PRIVATE cxx_std_23)

# Replaces the global operator new/delete to count allocations; see the probe's header comment.
tessera_allow_allocator_override(animation_scale_probe)

# Uninstrumented-baseline lane, same rule as cpu_benchmark below: the pinned numbers are Release
# timings on an uninstrumented build. The probe itself exits 77 in a Debug build (see
# SKIP_RETURN_CODE), so a dev-preset ctest run skips instead of comparing a different claim.
add_test(NAME animation_scale COMMAND animation_scale_probe)
set_tests_properties(animation_scale PROPERTIES LABELS uninstrumented_baseline SKIP_RETURN_CODE 77)

add_test(
    NAME cpu_benchmark
    COMMAND tessera_benchmark
        ${PROJECT_SOURCE_DIR}/tests/golden/perf/cpu_benchmark.txt)

# The stage profile's counters are deterministic (no clock): two collections must print the same
# report and the counters must describe the scenes they are named for. Timings are never checked.
add_test(NAME cpu_stage_profile COMMAND tessera_benchmark --profile-check)

# The budgets are wall-clock milliseconds measured on an uninstrumented Release build. Sanitizer
# instrumentation multiplies them, so the comparison is meaningless there; the sanitizer presets
# exclude the label (CMakePresets.json). A Debug build measures a different claim, so the benchmark
# skips there (exit 77) instead of failing a dev-preset ctest run.
set_tests_properties(cpu_benchmark PROPERTIES LABELS uninstrumented_baseline SKIP_RETURN_CODE 77)

# Campaign Phase 1 (backlog P5 evidence gate): the pinned chart-scaling measurement. It compares the
# streaming path (ChartSeriesRing append + decimation + SparklineRaster) with the options path
# (chart_with_appended / OptionsChartRaster append_data and set_spec) at growing series sizes.
# Allocation counts are exact per binary; the medians are trend-only. Timings are uninstrumented
# Release numbers, so in a Debug build the probe skips there (exit 77) like cpu_benchmark.
add_executable(chart_scale_probe chart_scale_probe.cpp chart_scale_options.cpp)
tessera_allow_allocator_override(chart_scale_probe)
# The counting operator-new replacement cannot link against the ThorVG archive, which defines its
# own global operator new/delete (tvgInitializer.cpp). tessera_path links that archive PRIVATE, so
# CMake places it on this executable's link line as a private dependency of a static library and
# pulls in the duplicate allocator symbols. Removing it from LINK_LIBRARIES does not help either:
# CMake recomputes the transitive closure from tessera_chart/tessera_path at generate time. The
# reliable lever is the linker: -Wl,--allow-multiple-definition with our counting definitions
# first (our objects precede the archive on the link line, so ours win). The probe rasterizes
# through the null path backend -- every scene build, copy and validation still runs for real;
# only the ThorVG pixel work is replaced by shape validation.
target_link_libraries(chart_scale_probe PRIVATE tessera_chart tessera_path)
if (NOT MSVC)
    target_link_options(chart_scale_probe PRIVATE "LINKER:--allow-multiple-definition")
endif()
target_compile_features(chart_scale_probe PRIVATE cxx_std_23)
add_test(
    NAME chart_scale_probe
    COMMAND chart_scale_probe
        ${PROJECT_SOURCE_DIR}/tests/golden/perf/chart_scale_budget.json)

set_tests_properties(chart_scale_probe PROPERTIES LABELS uninstrumented_baseline SKIP_RETURN_CODE 77)
# service_scale_probe (Campaign Phase 1, audit P12): background-service scale at 1k/10k/100k tasks
# -- completion-queue throughput, ManualClock wake ticks, DataStore fan-out, and a trend-only
# UI-responsiveness row under a real worker thread. Deterministic rows are asserted in the probe;
# wall times are trend-only and never gated. A Debug build is a different claim, so the entry
# skips there (exit 77) -- copied exactly from cpu_benchmark above.
add_executable(service_scale_probe service_scale_probe.cpp)
target_link_libraries(service_scale_probe PRIVATE tessera_app tessera_runtime)
target_compile_features(service_scale_probe PRIVATE cxx_std_23)
tessera_allow_allocator_override(service_scale_probe)
add_test(NAME service_scale COMMAND service_scale_probe)
set_tests_properties(service_scale PROPERTIES LABELS uninstrumented_baseline SKIP_RETURN_CODE 77)
