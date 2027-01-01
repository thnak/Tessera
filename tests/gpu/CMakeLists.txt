# SPDX-License-Identifier: MIT

tessera_add_test_executable(rhi_null_tests TEST rhi_null
    SOURCES rhi/rhi_null_tests.cpp
    LIBS tessera_rhi_null)

# RHI 1.28 draw 3D (ADR-099 section 4.3) on the null backend: the capability set, the recorded
# indexed command stream, and one rejection pin per rule 1-5.
tessera_add_test_executable(draw3d_null_tests TEST draw3d_null
    SOURCES rhi/draw3d_null_tests.cpp
    LIBS tessera_rhi_null)

# RHI 1.17 `copy_buffer_to_texture` (ADR-072) on the null backend: the validation matrix, the record and
# the command order. The pixels are read back by buffer_texture_copy_tests on a real device.
tessera_add_test_executable(buffer_texture_copy_null_tests TEST buffer_texture_copy_null
    SOURCES rhi/buffer_texture_copy_null_tests.cpp
    LIBS tessera_rhi_null)

# RHI 1.31 abstract resource transitions (ADR-146, issue #1854) on the null backend: the shared
# validation matrix, recorded order, empty no-op and render-pass refusal.
tessera_add_test_executable(resource_state_null_tests TEST resource_state_null
    SOURCES rhi/resource_state_null_tests.cpp
    LIBS tessera_rhi_null)

# RHI 1.35 external texture import (issue #1302) on the null backend: descriptor validation, the
# sampled-only refusal, capability honesty, the acquire/release handshake and the recorded bind.
tessera_add_test_executable(rhi_external_texture_null_tests TEST rhi_external_texture_null
    SOURCES rhi/rhi_external_texture_null_tests.cpp
    LIBS tessera_rhi_null)

add_executable(rhi_buffer_bounds_tests
    rhi/rhi_buffer_bounds_tests.cpp)
target_link_libraries(rhi_buffer_bounds_tests PRIVATE tessera_rhi_null)
if (TARGET tessera_rhi_vulkan)
    target_link_libraries(rhi_buffer_bounds_tests PRIVATE tessera_rhi_vulkan)
    target_compile_definitions(rhi_buffer_bounds_tests PRIVATE TESSERA_TEST_HAS_VULKAN)
endif()
add_test(NAME rhi_buffer_bounds COMMAND rhi_buffer_bounds_tests)

# Direct3D 12 backend checks (Windows, TESSERA_BUILD_D3D12=ON): pixels the conformance suite does not
# read. A host without a D3D12 device prints a skip line and exits 0.
if (TARGET tessera_rhi_d3d12)
    add_executable(d3d12_backend_tests
        rhi/d3d12_backend_tests.cpp)
    target_link_libraries(d3d12_backend_tests PRIVATE tessera_rhi_d3d12)
    add_test(NAME d3d12_backend COMMAND d3d12_backend_tests)
    set_tests_properties(d3d12_backend PROPERTIES SKIP_REGULAR_EXPRESSION "d3d12_backend: skipped")
endif()

# Direct3D 11 backend checks (Windows, TESSERA_BUILD_D3D11=ON; ADR-150): device, buffers and textures
# on the real adapter. A host without a D3D11 device prints a skip line and exits 0.
if (TARGET tessera_rhi_d3d11)
    add_executable(d3d11_backend_tests
        rhi/d3d11_backend_tests.cpp)
    target_link_libraries(d3d11_backend_tests PRIVATE tessera_rhi_d3d11)
    add_executable(d3d11_draw_tests
        rhi/d3d11_draw_tests.cpp)
    target_link_libraries(d3d11_draw_tests PRIVATE tessera_rhi_d3d11)
    add_test(NAME d3d11_draw COMMAND d3d11_draw_tests)
    set_tests_properties(d3d11_draw PROPERTIES SKIP_REGULAR_EXPRESSION "d3d11_backend: skipped")
    add_executable(d3d11_swapchain_tests
        rhi/d3d11_swapchain_tests.cpp)
    target_link_libraries(d3d11_swapchain_tests PRIVATE tessera_rhi_d3d11)
    add_test(NAME d3d11_swapchain COMMAND d3d11_swapchain_tests)
    set_tests_properties(d3d11_swapchain PROPERTIES SKIP_REGULAR_EXPRESSION "d3d11_backend: skipped|d3d11_swapchain: skipped")
    add_test(NAME d3d11_backend COMMAND d3d11_backend_tests)
    # The same programs on the WARP software adapter: the old-device path (ADR-150 item 2) runs on
    # any Windows machine, GPU or not.
    add_test(NAME d3d11_backend_warp COMMAND d3d11_backend_tests)
    add_test(NAME d3d11_draw_warp COMMAND d3d11_draw_tests)
    add_test(NAME d3d11_swapchain_warp COMMAND d3d11_swapchain_tests)
    set_tests_properties(d3d11_backend_warp d3d11_draw_warp d3d11_swapchain_warp PROPERTIES
        ENVIRONMENT "TESSERA_D3D11_ADAPTER=warp"
        SKIP_REGULAR_EXPRESSION "d3d11_backend: skipped|d3d11_swapchain: skipped")
    set_tests_properties(d3d11_backend PROPERTIES SKIP_REGULAR_EXPRESSION "d3d11_backend: skipped")
endif()

add_executable(rhi_memory_tests
    rhi/rhi_memory_tests.cpp)
target_link_libraries(rhi_memory_tests PRIVATE tessera_rhi_null)
if (TARGET tessera_rhi_vulkan)
    target_link_libraries(rhi_memory_tests PRIVATE tessera_rhi_vulkan)
    target_compile_definitions(rhi_memory_tests PRIVATE TESSERA_TEST_HAS_VULKAN)
endif()
add_test(NAME rhi_memory COMMAND rhi_memory_tests)

# RHI 1.35 external texture import (issue #1302) on a real Vulkan device: on this host the Win32
# interop extensions cannot be enabled, so the caps are empty and an import is refused cleanly. The
# Windows lane compiles the interop and accepts either reported answer.
add_executable(external_texture_backend_tests
    rhi/external_texture_backend_tests.cpp)
target_link_libraries(external_texture_backend_tests PRIVATE tessera_rhi_null)
if (TARGET tessera_rhi_vulkan)
    target_link_libraries(external_texture_backend_tests PRIVATE tessera_rhi_vulkan)
    target_compile_definitions(external_texture_backend_tests PRIVATE TESSERA_TEST_HAS_VULKAN)
endif()
add_test(NAME external_texture_backend COMMAND external_texture_backend_tests)
set_tests_properties(external_texture_backend PROPERTIES
    SKIP_REGULAR_EXPRESSION "external_texture_backend: skipped")

# NV12 sampling and the external-texture quad (RHI 1.37, issue #1302). The conversion coefficients
# and the renderer's recording run everywhere; the shader runs on any Vulkan device (lavapipe) with
# render targets standing in for the planes; the interop test needs a real Windows adapter with a
# D3D11 producer and prints a skip line without one.
tessera_add_test_executable(yuv_conversion_tests TEST yuv_conversion
    SOURCES external/yuv_conversion_tests.cpp
    LIBS tessera_gpu)
tessera_add_test_executable(external_fence_edges_tests TEST external_fence_edges
    SOURCES external/external_fence_edges_tests.cpp
    LIBS tessera_rhi_null)
tessera_add_test_executable(batched2d_external_null_tests TEST batched2d_external_null
    SOURCES external/batched2d_external_null_tests.cpp
    LIBS tessera_gpu tessera_frame_graph tessera_rhi_null)
if (TARGET tessera_rhi_vulkan)
    tessera_add_test_executable(nv12_shader_gpu_tests TEST nv12_shader_gpu
        SOURCES external/nv12_shader_gpu_tests.cpp
        LIBS tessera_gpu tessera_rhi_vulkan)
    set_tests_properties(nv12_shader_gpu PROPERTIES
        SKIP_REGULAR_EXPRESSION "nv12_shader: skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
    if (WIN32)
        add_library(tessera_d3d11_test_producer STATIC
            external/d3d11_producer.cpp)
        target_include_directories(tessera_d3d11_test_producer PUBLIC ${PROJECT_SOURCE_DIR}/include)
        target_compile_features(tessera_d3d11_test_producer PUBLIC cxx_std_23)
        target_link_libraries(tessera_d3d11_test_producer PUBLIC d3d11 dxgi)
        tessera_add_test_executable(external_interop_tests TEST external_interop
            SOURCES external/external_interop_tests.cpp
            LIBS tessera_gpu tessera_paint tessera_rhi_vulkan tessera_d3d11_test_producer)
        if (TARGET tessera_rhi_d3d12)
            target_link_libraries(external_interop_tests PRIVATE tessera_rhi_d3d12)
            target_compile_definitions(external_interop_tests PRIVATE TESSERA_TEST_HAS_D3D12)
        endif()
        set_tests_properties(external_interop PROPERTIES
            SKIP_REGULAR_EXPRESSION "external_interop: skipped"
            FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
    endif()
endif()

# Media Foundation and WASAPI playback of a generated clip (issue #1303).
if (WIN32)
    add_subdirectory(media)
endif()

# RHI 1.5 dual-source blend contract (issue #471 slice 1): `BlendMode::DualSource` plus
# `Device::supports_dual_source_blend()`. The null half runs everywhere and asserts the recorded
# blend mode; the Vulkan half creates a DualSource pipeline on a device that reports the feature and
# asserts the request is rejected on one that does not. A device without `dualSrcBlend` prints an
# explicit skip (ctest SKIP_REGULAR_EXPRESSION) rather than passing without creating anything.
# WebGPU's rejection is pinned in tests/unit/webgpu_mapping_tests.cpp, the host-buildable half of
# that backend.
add_executable(dual_source_blend_tests
    rhi/dual_source_blend_tests.cpp)
target_link_libraries(dual_source_blend_tests PRIVATE tessera_rhi_null)
if (TARGET tessera_rhi_vulkan)
    target_link_libraries(dual_source_blend_tests PRIVATE tessera_rhi_vulkan)
    target_compile_definitions(dual_source_blend_tests PRIVATE TESSERA_TEST_HAS_VULKAN)
endif()
add_test(NAME dual_source_blend COMMAND dual_source_blend_tests)
set_tests_properties(dual_source_blend PROPERTIES
    SKIP_REGULAR_EXPRESSION "skipped"
    FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

tessera_add_test_executable(batched2d_tests TEST batched2d
    SOURCES batched2d/batched2d_tests.cpp
    LIBS tessera_gpu tessera_rhi_null)

tessera_add_test_executable(frames_in_flight_tests TEST frames_in_flight
    SOURCES batched2d/frames_in_flight_tests.cpp
    LIBS tessera_gpu tessera_rhi_null)

# Isolated-layer seam (#242): render-pass break/copy/resume recording and the bounded offscreen
# target pool. Null backend, deterministic, runs everywhere.
tessera_add_test_executable(renderer_seam_tests TEST renderer_seam
    SOURCES batched2d/renderer_seam_tests.cpp
    LIBS tessera_gpu tessera_rhi_null)

# The renderer's pipeline axis for LCD text (#471): batch identity, replay binds, restore.
tessera_add_test_executable(lcd_pipeline_axis_tests TEST lcd_pipeline_axis
    SOURCES batched2d/lcd_pipeline_axis_tests.cpp
    LIBS tessera_gpu tessera_rhi_null)

# RHI 1.3 sampled render target (#254): the command order the glass composite records
# (attachment -> copy -> sample -> composite), the sampler state that travels with a target and the
# misuse every backend rejects. Null backend, deterministic, runs everywhere. The pixel proof is
# glass_composite_gpu below.
tessera_add_test_executable(sampled_target_tests TEST sampled_target
    SOURCES batched2d/sampled_target_tests.cpp
    LIBS tessera_gpu tessera_rhi_null)

# Glass composite (#244) through the real paint path on the null backend: paint_scene -> Batched2DSink
# -> Batched2DRenderer::draw_backdrop records break -> copy -> two blur passes -> composite, and the
# bounded fallbacks (no pipelines, exhausted pool, blur(0)) stay counted instead of throwing. A tree
# without a glass node keeps its single-pass stream. Runs everywhere.
add_executable(glass_paint_null_tests
    batched2d/glass_paint_null_tests.cpp)
target_link_libraries(glass_paint_null_tests PRIVATE tessera_style_assign
    tessera_gpu tessera_paint tessera_rhi_null)
add_test(NAME glass_paint_null COMMAND glass_paint_null_tests)

# Isolated layers (issue #227 slice 2) on the null backend: the pass and draw skeleton of one layer,
# nesting, the bounded pool, and the flat fallbacks. Runs everywhere.
tessera_add_test_executable(layer_null_tests TEST layer_null
    SOURCES batched2d/layer_null_tests.cpp
    LIBS tessera_gpu tessera_rhi_null)

# `mix-blend-mode` layers on the null backend: the backdrop copy, both sampled binds (RHI 1.27)
# and the counted `normal` fallbacks. Runs everywhere.
tessera_add_test_executable(layer_blend_null_tests TEST layer_blend_null
    SOURCES batched2d/layer_blend_null_tests.cpp
    LIBS tessera_gpu tessera_rhi_null)

# Layer masks (issue #617 slice 2) on the null backend: the pass and draw skeleton of a masked
# layer and every fallback. Runs everywhere.
# Per-fragment gradients (ADR-076) on the null backend: one quad per layer against the banded
# fallback (counted), the capability fallback, culling, the table limit and batching.
tessera_add_test_executable(gradient_null_tests TEST gradient_null
    SOURCES batched2d/gradient_null_tests.cpp
    LIBS tessera_gpu tessera_paint tessera_rhi_null)

tessera_add_test_executable(layer_mask_null_tests TEST layer_mask_null
    SOURCES batched2d/layer_mask_null_tests.cpp
    LIBS tessera_gpu tessera_rhi_null)
# The offscreen target pool itself (offscreen-layers.md section 5e): in-frame and cross-frame
# release, retirement, both caps, idle trim, zero steady-state allocation. Runs everywhere.
add_executable(offscreen_pool_tests
    batched2d/offscreen_pool_tests.cpp)
target_link_libraries(offscreen_pool_tests PRIVATE tessera_gpu tessera_rhi_null)
tessera_allow_allocator_override(offscreen_pool_tests)
add_test(NAME offscreen_pool COMMAND offscreen_pool_tests)
tessera_add_test_executable(layer_pool_null_tests TEST layer_pool_null
    SOURCES batched2d/layer_pool_null_tests.cpp
    LIBS tessera_gpu tessera_rhi_null)
# Retained layers (issue #617, offscreen-layers-retention.md): record once, composite while
# unchanged, invalidate, damage, budgets and trim, on the null backend. Runs everywhere.
tessera_add_test_executable(layer_retain_null_tests TEST layer_retain_null
    SOURCES batched2d/layer_retain_null_tests.cpp
    LIBS tessera_gpu tessera_rhi_null)
# A mask with a `mask-composite` part inside a retained layer: recorded once, skipped on a hit.
tessera_add_test_executable(layer_retain_mask_null_tests TEST layer_retain_mask_null
    SOURCES batched2d/layer_retain_mask_null_tests.cpp
    LIBS tessera_gpu tessera_rhi_null)
tessera_add_test_executable(layer_filter_null_tests TEST layer_filter_null
    SOURCES batched2d/layer_filter_null_tests.cpp
    LIBS tessera_gpu tessera_rhi_null)

# What a layer `filter` needs from the window's frame target: nothing (no offscreen frame target, no
# region copy or resample of it), unlike glass. Counters before/after on a filter-only scene.
add_executable(filter_frame_target_tests
    batched2d/filter_frame_target_tests.cpp)
target_link_libraries(filter_frame_target_tests PRIVATE tessera_style_assign
    tessera_gpu tessera_paint tessera_rhi_null)
add_test(NAME filter_frame_target COMMAND filter_frame_target_tests)

tessera_add_test_executable(damage_redraw_tests TEST damage_redraw
    SOURCES batched2d/damage_redraw_tests.cpp
    LIBS tessera_gpu tessera_rhi_null tessera_damage)

tessera_add_test_executable(cull_tests TEST cull
    SOURCES batched2d/cull_tests.cpp
    LIBS tessera_gpu tessera_rhi_null tessera_damage)

# Batch-split attribution (issue #480 part 2): why a frame's batches ended, so the texture share
# descriptor indexing would remove is a measured number instead of a guess. Null backend.
tessera_add_test_executable(batch_split_tests TEST batch_split
    SOURCES batched2d/batch_split_tests.cpp
    LIBS tessera_gpu tessera_rhi_null)

# Texture-array fallback (RHI 1.7, issue #480 part 2): a device without descriptor indexing reports
# capacity 0, refuses the array pipeline and the array bind by name, and keeps the one-set path.
tessera_add_test_executable(texture_array_fallback_tests TEST texture_array_fallback
    SOURCES batched2d/texture_array_fallback_tests.cpp
    LIBS tessera_gpu tessera_rhi_null)

set(TESSERA_FONT_FIXTURE
    "${CMAKE_CURRENT_SOURCE_DIR}/../fixtures/fonts/NotoSans-Regular.ttf")
get_filename_component(TESSERA_FONT_FIXTURE "${TESSERA_FONT_FIXTURE}" REALPATH)

set(TESSERA_BIDI_FONT_FIXTURE
    "${CMAKE_CURRENT_SOURCE_DIR}/../fixtures/fonts/NotoSansHebrew-Regular.ttf")
get_filename_component(TESSERA_BIDI_FONT_FIXTURE "${TESSERA_BIDI_FONT_FIXTURE}" REALPATH)

# ADR-049 drift guard: the batched2d GLSL (embedded as text, no glslc needed) and the embedded WGSL
# twin declare the same interface. Runs in every build, Android included, because the GLSL is read
# on the host at configure time and shipped in the executable: the test reads no source-tree paths
# (issue #92). The tool-backed checks are opt-in (TESSERA_SHADER_CROSS, tools/shaders).
add_executable(shader_parity_tests
    shaders/shader_parity_tests.cpp)
target_link_libraries(shader_parity_tests PRIVATE tessera_gpu tessera_webgpu_mapping)

# Embed the authored GLSL at configure time. configure_file re-runs automatically when either
# shader changes (CMAKE_CONFIGURE_DEPENDS), so the embedded copy cannot drift from the sources.
set(TESSERA_BATCHED2D_GLSL_DIR
    "${PROJECT_SOURCE_DIR}/src/rendering/backend/vulkan/shaders")
file(READ "${TESSERA_BATCHED2D_GLSL_DIR}/batched2d.vert" TESSERA_BATCHED2D_VERT_GLSL)
file(READ "${TESSERA_BATCHED2D_GLSL_DIR}/batched2d.frag" TESSERA_BATCHED2D_FRAG_GLSL)
# The LCD variant's fragment stage (issue #471), embedded so the parity test can pin that its
# clip/SDF/shadow logic cannot drift from batched2d.frag (ADR-068 slice 3 moved both to the clip
# record buffer, and a divergence there would be invisible until a golden moved).
file(READ "${TESSERA_BATCHED2D_GLSL_DIR}/batched2d_lcd.frag" TESSERA_BATCHED2D_LCD_FRAG_GLSL)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${TESSERA_BATCHED2D_GLSL_DIR}/batched2d.vert"
    "${TESSERA_BATCHED2D_GLSL_DIR}/batched2d.frag"
    "${TESSERA_BATCHED2D_GLSL_DIR}/batched2d_lcd.frag")
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated")
# LF output so the embedded text is byte-identical to the authored files (the repo stores shaders
# with LF, .gitattributes `eol=lf`) and the generated header is the same on every host.
configure_file(shaders/batched2d_glsl_sources.hpp.in
    "${CMAKE_CURRENT_BINARY_DIR}/generated/batched2d_glsl_sources.hpp" @ONLY NEWLINE_STYLE LF)
target_include_directories(shader_parity_tests PRIVATE
    "${CMAKE_CURRENT_BINARY_DIR}/generated")
if (TARGET tessera_rhi_vulkan)
    target_link_libraries(shader_parity_tests PRIVATE tessera_rhi_vulkan)
    target_compile_definitions(shader_parity_tests PRIVATE TESSERA_TEST_HAS_VULKAN)
endif()
add_test(NAME shader_parity COMMAND shader_parity_tests)

add_executable(text_render_tests
    text/text_render_tests.cpp)
target_link_libraries(text_render_tests PRIVATE tessera_text_render tessera_rhi_null)
add_test(NAME text_render COMMAND text_render_tests "${TESSERA_FONT_FIXTURE}")

add_executable(text_render_faces_tests
    text/text_render_faces_tests.cpp)
target_link_libraries(text_render_faces_tests PRIVATE tessera_text_render tessera_rhi_null)
add_test(NAME text_render_faces COMMAND text_render_faces_tests
    "${TESSERA_FONT_FIXTURE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/../fixtures/fonts/NotoSansHebrew-Regular.ttf")

# Path raster cache -> batched2d textured draw. The null-device section runs everywhere; the Vulkan
# readback cases are compiled in only when the Vulkan backend is part of the build.
add_executable(path_texture_draw_tests
    batched2d/path_texture_draw_tests.cpp)
target_link_libraries(path_texture_draw_tests PRIVATE
    tessera_gpu tessera_path tessera_rhi_null)
target_compile_definitions(path_texture_draw_tests PRIVATE
    TESSERA_SVG_FIXTURE_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures/svg")
if (TARGET tessera_rhi_vulkan)
    target_link_libraries(path_texture_draw_tests PRIVATE tessera_rhi_vulkan)
    target_compile_definitions(path_texture_draw_tests PRIVATE TESSERA_TEST_HAS_VULKAN)
endif()
add_test(NAME path_texture_draw COMMAND path_texture_draw_tests)
set_tests_properties(path_texture_draw PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

# Integer-exact nearest sampling (issue #682): push_texture_exact must equal the CPU rule byte for
# byte where the hardware nearest sampler is not exact (2:1 and fractional ratios). Vulkan only; the
# test skips when no device is available.
if (TARGET tessera_rhi_vulkan)
    add_executable(texture_exact_tests
        batched2d/texture_exact_tests.cpp)
    target_link_libraries(texture_exact_tests PRIVATE tessera_gpu tessera_rhi_vulkan)
    add_test(NAME texture_exact COMMAND texture_exact_tests)
endif()

# Manual measurement tool (not a CTest): path upload / cache-hit / SVG decode cost on a real device.
if (TARGET tessera_rhi_vulkan)
    add_executable(path_texture_measure
        batched2d/path_texture_measure.cpp)
    target_link_libraries(path_texture_measure PRIVATE
        tessera_gpu tessera_path tessera_rhi_null tessera_rhi_vulkan)
    target_compile_definitions(path_texture_measure PRIVATE
        TESSERA_SVG_FIXTURE_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures/svg")

    # Manual measurement tool (not a CTest): where the CPU and GPU route of PathTextureCache cross
    # over, per fixture and size (ADR-071).
    add_executable(path_route_measure
        batched2d/path_route_measure.cpp)
    target_link_libraries(path_route_measure PRIVATE
        tessera_gpu tessera_path tessera_rhi_null tessera_rhi_vulkan)
    target_compile_definitions(path_route_measure PRIVATE
        TESSERA_SVG_FIXTURE_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures/svg")

    # Manual measurement tool (not a CTest): CPU raster + upload cost at 4K, the numbers behind the
    # decision to move vector paths and other CPU-produced pixels onto the GPU.
    add_executable(cpu_to_gpu_4k_measure
        batched2d/cpu_to_gpu_4k_measure.cpp
        batched2d/cpu_to_gpu_4k_hypotheses.cpp
        batched2d/cpu_to_gpu_4k_create_texture.cpp)
    target_link_libraries(cpu_to_gpu_4k_measure PRIVATE
        tessera_gpu tessera_path tessera_image tessera_rhi_vulkan)

# Manual measurement tool (not a CTest): steady-state cost of an animated 4K vector scene on the GPU
# path rasterizer (issue #685), next to the ThorVG numbers above.
add_executable(gpu_path_animated_measure
    batched2d/gpu_path_animated_measure.cpp)
target_link_libraries(gpu_path_animated_measure PRIVATE tessera_path tessera_rhi_vulkan)

# Manual measurement tool (not a CTest): glyph outlines through the GPU path rasterizer, issue #686
# step 2 (docs/design/text-gpu-raster.md).
add_executable(glyph_gpu_raster_measure
    batched2d/glyph_gpu_raster_measure.cpp)
target_link_libraries(glyph_gpu_raster_measure PRIVATE tessera_path tessera_rhi_vulkan tessera_freetype)
endif()

# Manual measurement tool (not a CTest): the number issue #480 part 2 is gated on. It paints an
# interleaved image+text scene through the production paint path and reports the batch-split
# attribution, so the texture share descriptor indexing would remove is measured instead of guessed.
# The raster-image fixture is embedded, so the tool needs no runtime filesystem.
include(${PROJECT_SOURCE_DIR}/cmake/TesseraAssets.cmake)
add_executable(texture_batch_measure
    batched2d/texture_batch_measure.cpp)
tessera_embed_assets(texture_batch_measure
    MANIFEST ${PROJECT_SOURCE_DIR}/tests/fixtures/assets/images.manifest
    NAMESPACE tessera::test::texture_batch_measure::fixtures
    STEM texture_batch_measure)
target_link_libraries(texture_batch_measure PRIVATE tessera_style_assign
    tessera_gpu tessera_paint tessera_text_render tessera_image tessera_asset_image
    tessera_rhi_null)
if (TARGET tessera_rhi_vulkan)
    target_link_libraries(texture_batch_measure PRIVATE tessera_rhi_vulkan)
    target_compile_definitions(texture_batch_measure PRIVATE TESSERA_TEST_HAS_VULKAN)
endif()

# Backend-selectable RHI conformance suite plus its deterministic summary (ADR-049, issue #161).
add_subdirectory(conformance)

# Per-test golden tolerances: tests/golden/tolerance.json is the single source, resolved here at
# configure time through scripts/golden_tolerances.py. A test without an explicit entry inherits the
# file's "defaults" block, and an unknown/malformed file fails the configure step instead of
# silently loosening what a golden accepts.
if (NOT Python3_EXECUTABLE)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
endif()
set(TESSERA_GOLDEN_TOLERANCE_SCRIPT "${PROJECT_SOURCE_DIR}/scripts/golden_tolerances.py")
function(tessera_golden_tolerances name tolerance_var max_mismatch_var)
    foreach(field tolerance max_mismatch)
        execute_process(
            COMMAND "${Python3_EXECUTABLE}" -B "${TESSERA_GOLDEN_TOLERANCE_SCRIPT}"
                --name "${name}" --field "${field}"
            OUTPUT_VARIABLE value
            OUTPUT_STRIP_TRAILING_WHITESPACE
            RESULT_VARIABLE result)
        if (NOT result EQUAL 0)
            message(FATAL_ERROR
                "tolerance.json: cannot resolve ${field} for '${name}' (${result}): ${value}")
        endif()
        if (field STREQUAL "tolerance")
            set(tolerance "${value}")
        else()
            set(max_mismatch "${value}")
        endif()
    endforeach()
    set(${tolerance_var} "${tolerance}" PARENT_SCOPE)
    set(${max_mismatch_var} "${max_mismatch}" PARENT_SCOPE)
endfunction()

# Cross-backend image parity harness (issue #245); the directory owns its targets and ctest entries.
add_subdirectory(backends)

# AF6 (issue #178, ADR-050 section 7): native surfaces and the renderer that composites into one.
# The directory owns its targets and ctest entries, so this lane adds one line here and no shared
# registration.
add_subdirectory(surfaces)

if (TARGET batched2d_poc)
    tessera_golden_tolerances(batched2d_cpu_golden
        TESSERA_TOL_CPU_GOLDEN TESSERA_MAX_CPU_GOLDEN)
    tessera_golden_tolerances(batched2d_cpu_text_golden
        TESSERA_TOL_CPU_TEXT TESSERA_MAX_CPU_TEXT)
    tessera_golden_tolerances(batched2d_golden TESSERA_TOL_BATCHED2D TESSERA_MAX_BATCHED2D)
    tessera_golden_tolerances(batched2d_overlay_golden
        TESSERA_TOL_OVERLAY TESSERA_MAX_OVERLAY)
    tessera_golden_tolerances(batched2d_text_golden TESSERA_TOL_TEXT TESSERA_MAX_TEXT)
    tessera_golden_tolerances(batched2d_shapes_golden
        TESSERA_TOL_SHAPES TESSERA_MAX_SHAPES)
    tessera_golden_tolerances(batched2d_shadow_golden
        TESSERA_TOL_SHADOW TESSERA_MAX_SHADOW)
endif()

if (TARGET batched2d_poc)
    add_test(
        NAME batched2d_vulkan_smoke
        COMMAND batched2d_poc --backend vulkan --width 128 --height 128 --golden
            --out ${CMAKE_CURRENT_BINARY_DIR}/batched2d_smoke.png)
    add_test(
        NAME batched2d_vulkan_validation
        COMMAND batched2d_poc --backend vulkan --width 128 --height 128 --validation --golden
            --out ${CMAKE_CURRENT_BINARY_DIR}/batched2d_validation.png)
endif()

if (WIN32 AND TARGET batched2d_poc AND TARGET tessera_rhi_vulkan)
    add_test(
        NAME batched2d_windowed_smoke
        COMMAND batched2d_poc --backend vulkan --windowed --frames 3 --width 256 --height 256)
    # A run that renders nothing still exits 0, so require the three frames (or an explicit skip).
    set_tests_properties(batched2d_windowed_smoke PROPERTIES
        PASS_REGULAR_EXPRESSION "rendered=3 |skipped")
    # Scene-driven render-on-demand: only startup and the two scripted scene changes may render,
    # and the loop must idle between them. PASS_REGULAR_EXPRESSION ignores the exit code, so the
    # expression carries the whole check.
    add_test(
        NAME batched2d_on_demand
        COMMAND batched2d_poc --backend vulkan --on-demand --validation --width 320 --height 240)
    # Validation must stay clean: the on-demand path uses LoadOp::Load on swapchain images, which
    # caught a missing layout transition (PRESENT_SRC assumed for a freshly created image).
    set_tests_properties(batched2d_on_demand PROPERTIES
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]"
        PASS_REGULAR_EXPRESSION "on-demand: rendered=([3-9]|[1-9][0-9]+) presented=[0-9]+ scripted=2 events=[0-9]+ idle_waits=[1-9][0-9]* unjustified=0 missed=0|skipped")
endif()

if (TARGET batched2d_poc)
    add_test(
        NAME batched2d_cpu_golden
        COMMAND batched2d_poc --backend cpu --tolerance ${TESSERA_TOL_CPU_GOLDEN}
            --max-mismatch ${TESSERA_MAX_CPU_GOLDEN}
            --out ${CMAKE_CURRENT_BINARY_DIR}/batched2d_cpu_golden.png
            --compare ${CMAKE_CURRENT_SOURCE_DIR}/../golden/baseline/batched2d/dashboard_cpu.png)

    add_test(
        NAME batched2d_cpu_text_golden
        COMMAND batched2d_poc --backend cpu --cpu-text --font ${TESSERA_FONT_FIXTURE}
            --text "Tessera CPU text" --text-size 20 --width 320 --height 160
            --tolerance ${TESSERA_TOL_CPU_TEXT} --max-mismatch ${TESSERA_MAX_CPU_TEXT}
            --out ${CMAKE_CURRENT_BINARY_DIR}/batched2d_cpu_text_golden.png
            --compare
            ${CMAKE_CURRENT_SOURCE_DIR}/../golden/baseline/batched2d/dashboard_text_cpu.png)
endif()

# Wider CPU paint corpus: borders, nested clips and linear gradients painted by the shared paint pass
# into the deterministic CPU sink. Vulkan-free, so it runs on every platform; the committed baselines
# under tests/golden/baseline/cpu_wide/ are compared bit-exactly and regenerated only through
# `cpu_wide_golden_tests --update-goldens` on the CPU path.
add_executable(cpu_wide_golden_tests
    cpu_wide_golden_tests.cpp
    cpu_wide_gradient_scenes.cpp
    cpu_wide_mask_scenes.cpp
    cpu_wide_stop_scenes.cpp
    cpu_wide_rounded_scenes.cpp)
target_include_directories(cpu_wide_golden_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/tools/poc/batched2d)
target_compile_definitions(cpu_wide_golden_tests PRIVATE
    TESSERA_CPU_WIDE_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/baseline/cpu_wide")
target_link_libraries(cpu_wide_golden_tests PRIVATE tessera_style_assign
    tessera_paint
    tessera_software
    tessera_golden
    tessera_stb)
add_test(NAME cpu_wide_golden COMMAND cpu_wide_golden_tests)

# The streaming dashboard sample (issue #184): scripted sustained load, CPU-rasterizer goldens
# (bit-exact, tests/golden/baseline/stream_dashboard/), the damage-only == full-paint equivalence at
# every sampled frame, and the frame-budget accounting. Vulkan-free. Regenerate:
# `stream_dashboard_golden_tests --update-goldens`.
add_executable(stream_dashboard_golden_tests
    stream_dashboard_golden_tests.cpp)
target_include_directories(stream_dashboard_golden_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/tools/poc/batched2d)
target_compile_definitions(stream_dashboard_golden_tests PRIVATE
    TESSERA_STREAM_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/baseline/stream_dashboard")
target_link_libraries(stream_dashboard_golden_tests PRIVATE
    tessera_stream_dashboard
    tessera_software
    tessera_golden
    tessera_diagnostics
    tessera_stb)
add_test(NAME stream_dashboard_golden COMMAND stream_dashboard_golden_tests)

# Zero allocations on the dashboard's sustained per-frame path, measured by replaced global
# operator new/delete (the chart_node_allocation technique), so it is its own executable.
add_executable(stream_dashboard_allocation
    stream_dashboard_allocation.cpp)
target_link_libraries(stream_dashboard_allocation PRIVATE tessera_stream_dashboard)
tessera_allow_allocator_override(stream_dashboard_allocation)
add_test(NAME stream_dashboard_allocation COMMAND stream_dashboard_allocation)

# The CPU twin of isolated layers and layer masks through `CpuPaintSink` (issue #617): the sink calls,
# the mask's refusals and the paint pass's group opacity. Vulkan-free.
add_executable(cpu_layer_sink_tests
    cpu_layer_sink_tests.cpp)
target_include_directories(cpu_layer_sink_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/tools/poc/batched2d)
target_link_libraries(cpu_layer_sink_tests PRIVATE tessera_style_assign
    tessera_paint
    tessera_software)
add_test(NAME cpu_layer_sink COMMAND cpu_layer_sink_tests)

# The CSS colour filter functions on the CPU twin (issue #617), against Chromium measurements.
add_executable(cpu_color_filter_tests
    cpu_color_filter_tests.cpp)
target_include_directories(cpu_color_filter_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/tools/poc/batched2d
    ${PROJECT_SOURCE_DIR}/tests/fixtures)
target_link_libraries(cpu_color_filter_tests PRIVATE tessera_style_assign
    tessera_paint
    tessera_software)
add_test(NAME cpu_color_filter COMMAND cpu_color_filter_tests)

# Exact rounded corners of the CPU sink (issue #617): a rounded rect, a rounded clip and a
# gradient's rounded border box against an independent circle test, plus the anti-aliased mode.
add_executable(cpu_rounded_sink_tests
    cpu_rounded_sink_tests.cpp)
target_include_directories(cpu_rounded_sink_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/tools/poc/batched2d)
target_link_libraries(cpu_rounded_sink_tests PRIVATE
    tessera_paint
    tessera_software)
add_test(NAME cpu_rounded_sink COMMAND cpu_rounded_sink_tests)

if (UNIX AND TARGET batched2d_poc)
    find_file(TESSERA_LAVAPIPE_ICD
        NAMES lvp_icd.x86_64.json lvp_icd.json
        PATHS /usr/share/vulkan/icd.d /etc/vulkan/icd.d)

    if (TESSERA_LAVAPIPE_ICD)
        add_test(
            NAME batched2d_golden
            COMMAND batched2d_poc --backend vulkan --golden --tolerance ${TESSERA_TOL_BATCHED2D}
                --max-mismatch ${TESSERA_MAX_BATCHED2D}
                --out ${CMAKE_CURRENT_BINARY_DIR}/batched2d_golden.png
                --compare ${CMAKE_CURRENT_SOURCE_DIR}/../golden/baseline/batched2d/dashboard.png)
        set_tests_properties(batched2d_golden PROPERTIES
            ENVIRONMENT "VK_ICD_FILENAMES=${TESSERA_LAVAPIPE_ICD}")

        add_test(
            NAME batched2d_overlay_golden
            COMMAND batched2d_poc --backend vulkan --golden --overlay
                --font ${TESSERA_FONT_FIXTURE} --tolerance ${TESSERA_TOL_OVERLAY}
                --max-mismatch ${TESSERA_MAX_OVERLAY}
                --out ${CMAKE_CURRENT_BINARY_DIR}/batched2d_overlay_golden.png
                --compare ${CMAKE_CURRENT_SOURCE_DIR}/../golden/baseline/batched2d/dashboard_overlay.png)
        set_tests_properties(batched2d_overlay_golden PROPERTIES
            ENVIRONMENT "VK_ICD_FILENAMES=${TESSERA_LAVAPIPE_ICD}")

        add_test(
            NAME batched2d_text_golden
            COMMAND batched2d_poc --backend vulkan --golden
                --font ${TESSERA_FONT_FIXTURE} --tolerance ${TESSERA_TOL_TEXT}
                --max-mismatch ${TESSERA_MAX_TEXT}
                --out ${CMAKE_CURRENT_BINARY_DIR}/batched2d_text_golden.png
                --compare ${CMAKE_CURRENT_SOURCE_DIR}/../golden/baseline/batched2d/dashboard_text.png)
        set_tests_properties(batched2d_text_golden PROPERTIES
            ENVIRONMENT "VK_ICD_FILENAMES=${TESSERA_LAVAPIPE_ICD}")

        add_test(
            NAME batched2d_shapes_golden
            COMMAND batched2d_poc --backend vulkan --golden --shapes --tolerance ${TESSERA_TOL_SHAPES}
                --max-mismatch ${TESSERA_MAX_SHAPES}
                --out ${CMAKE_CURRENT_BINARY_DIR}/batched2d_shapes_golden.png
                --compare ${CMAKE_CURRENT_SOURCE_DIR}/../golden/baseline/batched2d/dashboard_shapes.png)
        set_tests_properties(batched2d_shapes_golden PROPERTIES
            ENVIRONMENT "VK_ICD_FILENAMES=${TESSERA_LAVAPIPE_ICD}")

        # An outer box-shadow is painted only outside the border box (issue #461), so a transparent
        # box shows the page through its own (rounded) box. The baseline is lavapipe-only and is
        # generated on a Linux lane with:
        #   VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.x86_64.json \
        #   ./build/dev/tools/poc/batched2d/batched2d_poc --backend vulkan --golden --shadow-clip \
        #       --width 320 --height 200 \
        #       --out tests/golden/baseline/batched2d/shadow_clip.png
        add_test(
            NAME batched2d_shadow_golden
            COMMAND batched2d_poc --backend vulkan --golden --shadow-clip --width 320 --height 200
                --tolerance ${TESSERA_TOL_SHADOW} --max-mismatch ${TESSERA_MAX_SHADOW}
                --out ${CMAKE_CURRENT_BINARY_DIR}/batched2d_shadow_golden.png
                --compare ${CMAKE_CURRENT_SOURCE_DIR}/../golden/baseline/batched2d/shadow_clip.png)
        set_tests_properties(batched2d_shadow_golden PROPERTIES
            ENVIRONMENT "VK_ICD_FILENAMES=${TESSERA_LAVAPIPE_ICD}")

        add_test(
            NAME batched2d_windowed_smoke
            COMMAND batched2d_poc --backend vulkan --windowed --frames 3 --width 256 --height 256)
        set_tests_properties(batched2d_windowed_smoke PROPERTIES
            ENVIRONMENT "VK_ICD_FILENAMES=${TESSERA_LAVAPIPE_ICD}"
            PASS_REGULAR_EXPRESSION "rendered=3 |skipped")
        add_test(
            NAME batched2d_on_demand
            COMMAND batched2d_poc --backend vulkan --on-demand --validation --width 320 --height 240)
        set_tests_properties(batched2d_on_demand PROPERTIES
            ENVIRONMENT "VK_ICD_FILENAMES=${TESSERA_LAVAPIPE_ICD}"
            FAIL_REGULAR_EXPRESSION "\\[vulkan\\]"
            PASS_REGULAR_EXPRESSION "on-demand: rendered=([3-9]|[1-9][0-9]+) presented=[0-9]+ scripted=2 events=[0-9]+ idle_waits=[1-9][0-9]* unjustified=0 missed=0|skipped")
    endif()
endif()

if (TARGET tessera_rhi_vulkan)
    add_executable(damage_equivalence_tests
        batched2d/damage_equivalence_tests.cpp)
    target_link_libraries(damage_equivalence_tests PRIVATE
        tessera_gpu tessera_damage tessera_golden tessera_rhi_vulkan)
    add_test(NAME damage_equivalence COMMAND damage_equivalence_tests)

    add_executable(rounded_clip_tests
        batched2d/rounded_clip_tests.cpp)
    target_link_libraries(rounded_clip_tests PRIVATE tessera_gpu tessera_rhi_vulkan)
    add_test(NAME rounded_clip COMMAND rounded_clip_tests)
    set_tests_properties(rounded_clip PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # `clip-path: polygon()` (ADR-068 slice 5, issue #673): every pixel of a polygon-clipped quad is
    # compared with the CPU reference, for convex, concave, self-intersecting (both fill rules),
    # nested and over-limit polygons.
    add_executable(polygon_clip_tests
        batched2d/polygon_clip_tests.cpp)
    target_link_libraries(polygon_clip_tests PRIVATE
        tessera_gpu tessera_paint tessera_software tessera_style_values tessera_rhi_vulkan)
    add_test(NAME polygon_clip COMMAND polygon_clip_tests)
    set_tests_properties(polygon_clip PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # An animated `clip-path` (ADR-068 slice 6, issue #674): a polygon morph sampled from keyframes
    # at fixed steps, every frame compared pixel for pixel with the CPU reference.
    add_executable(clip_path_animation_tests
        batched2d/clip_path_animation_tests.cpp)
    target_link_libraries(clip_path_animation_tests PRIVATE
        tessera_gpu tessera_paint tessera_software tessera_animation tessera_style_values
        tessera_rhi_vulkan)
    target_include_directories(clip_path_animation_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/batched2d)
    target_include_directories(polygon_clip_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/batched2d)
    add_test(NAME clip_path_animation COMMAND clip_path_animation_tests)
    set_tests_properties(clip_path_animation PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # An outer box-shadow is painted only outside the border box (issue #461): a real readback
    # proves a transparent node shows the page colour inside its own (rounded) box, through the
    # renderer's Gaussian quad and through the paint pass for both the sharp and the blurred path.
    add_executable(shadow_clip_gpu_tests
        batched2d/shadow_clip_gpu_tests.cpp)
    target_link_libraries(shadow_clip_gpu_tests PRIVATE tessera_style_assign
        tessera_gpu tessera_paint tessera_rhi_vulkan)
    add_test(NAME shadow_clip_gpu COMMAND shadow_clip_gpu_tests)
    set_tests_properties(shadow_clip_gpu PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # The inset box-shadow branch of the fragment shader against Chromium (issue #612): six scenes
    # through the paint pass. The branch was unreachable behind the outer-shadow test (mode > 1000
    # ahead of mode > 2000) until this test caught it. Skips without a Vulkan device.
    add_executable(inset_shadow_gpu_tests
        batched2d/inset_shadow_gpu_tests.cpp)
    target_include_directories(inset_shadow_gpu_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/batched2d)
    target_link_libraries(inset_shadow_gpu_tests PRIVATE tessera_style_assign tessera_gpu tessera_paint tessera_rhi_vulkan)
    add_test(NAME inset_shadow_gpu COMMAND inset_shadow_gpu_tests)
    set_tests_properties(inset_shadow_gpu PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # Isolated-layer seam (#242) pixel test: draw, break the pass, copy a region, resume, draw.
    add_executable(renderer_seam_gpu_tests
        batched2d/renderer_seam_gpu_tests.cpp)
    target_link_libraries(renderer_seam_gpu_tests PRIVATE tessera_gpu tessera_rhi_vulkan)
    add_test(NAME renderer_seam_gpu COMMAND renderer_seam_gpu_tests)
    set_tests_properties(renderer_seam_gpu PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # LCD text compositing (#471): a real readback proves the per-channel blend, the grayscale
    # pipeline's alpha-only read, the no-pipeline fallback and the frame pipeline's restore. Skips
    # on a device without dualSrcBlend.
    add_executable(lcd_text_gpu_tests
        batched2d/lcd_text_gpu_tests.cpp)
    target_link_libraries(lcd_text_gpu_tests PRIVATE tessera_gpu tessera_rhi_vulkan)
    add_test(NAME lcd_text_gpu COMMAND lcd_text_gpu_tests)
    set_tests_properties(lcd_text_gpu PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # Texture arrays via descriptor indexing (RHI 1.7, issue #480 part 2): an alternating-texture
    # scene records one draw instead of one per switch, and its pixels are byte-identical to the
    # one-set-per-texture path. Skips on a device without the capability.
    add_executable(texture_array_gpu_tests
        batched2d/texture_array_gpu_tests.cpp)
    target_link_libraries(texture_array_gpu_tests PRIVATE tessera_gpu tessera_rhi_vulkan)
    add_test(NAME texture_array_gpu COMMAND texture_array_gpu_tests)
    set_tests_properties(texture_array_gpu PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # RHI 1.6 mip chain (#491) pixel test: a 1px checkerboard drawn at a 3x downscale aliases to pure
    # black/white with one level and reads mid-grey with a full chain. Skips without a Vulkan
    # device or a format that can be blitted.
    add_executable(texture_mips_gpu_tests
        batched2d/texture_mips_gpu_tests.cpp)
    target_link_libraries(texture_mips_gpu_tests PRIVATE tessera_gpu tessera_rhi_vulkan)
    add_test(NAME texture_mips_gpu COMMAND texture_mips_gpu_tests)
    set_tests_properties(texture_mips_gpu PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # RHI 1.9 `Texture::write_region` (#681) pixel test: a rectangle written from a pitched and from a
    # tightly packed source lands exactly, nothing outside it moves, a texture filled by bands equals
    # one created whole. Skips without a Vulkan device.
    add_executable(texture_write_region_tests
        batched2d/texture_write_region_tests.cpp)
    target_link_libraries(texture_write_region_tests PRIVATE tessera_gpu tessera_rhi_vulkan)
    add_test(NAME texture_write_region COMMAND texture_write_region_tests)
    set_tests_properties(texture_write_region PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # RHI 1.17 `copy_buffer_to_texture` (ADR-072): staging, storage and compute-fed sources read back
    # through the pipeline. The compute case reuses the compute probe shader, compiled below, and is
    # compiled out where glslc is absent. Skips without a Vulkan device.
    add_executable(buffer_texture_copy_tests
        batched2d/buffer_texture_copy_tests.cpp)
    target_link_libraries(buffer_texture_copy_tests PRIVATE tessera_gpu tessera_rhi_vulkan)
    if (Vulkan_GLSLC_EXECUTABLE)
        target_compile_definitions(buffer_texture_copy_tests PRIVATE TESSERA_HAS_COPY_PROBE)
        target_include_directories(buffer_texture_copy_tests PRIVATE
            ${CMAKE_CURRENT_BINARY_DIR}/generated)
        add_dependencies(buffer_texture_copy_tests compute_dispatch_tests)
    endif()
    add_test(NAME buffer_texture_copy COMMAND buffer_texture_copy_tests)
    set_tests_properties(buffer_texture_copy PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # Frame source to texture through the streaming uploader (#1837). Skips without a Vulkan device.
    add_executable(frame_upload_tests
        batched2d/frame_upload_tests.cpp)
    target_link_libraries(frame_upload_tests PRIVATE tessera_frames_upload tessera_gpu
        tessera_rhi_vulkan)
    add_test(NAME frame_upload COMMAND frame_upload_tests)
    set_tests_properties(frame_upload PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # GPU path rasterizer (ADR-071) through the production encoder and pipelines, handed to a texture
    # with copy_buffer_to_texture (ADR-072). Skips without a Vulkan device or without compute.
    add_executable(path_raster_gpu_tests
        batched2d/path_raster_gpu_tests.cpp)
    target_link_libraries(path_raster_gpu_tests PRIVATE tessera_gpu tessera_path tessera_rhi_vulkan)
    add_test(NAME path_raster_gpu COMMAND path_raster_gpu_tests)
    set_tests_properties(path_raster_gpu PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # GpuPathRasterizer batching: several rasters, one submission, slot reuse. Skips like the above.
    add_executable(path_raster_batch_gpu_tests
        batched2d/path_raster_batch_gpu_tests.cpp)
    target_link_libraries(path_raster_batch_gpu_tests PRIVATE tessera_gpu tessera_path tessera_rhi_vulkan)
    add_test(NAME path_raster_batch_gpu COMMAND path_raster_batch_gpu_tests)
    set_tests_properties(path_raster_batch_gpu PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # GPU path rasterizer against ThorVG on the committed corpus (issue #685): per-scene tolerance
    # table in the test. Skips without Vulkan, compute or a ThorVG build.
    add_executable(path_raster_thorvg_compare_tests
        batched2d/path_raster_thorvg_compare_tests.cpp)
    target_include_directories(path_raster_thorvg_compare_tests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/batched2d)
    target_link_libraries(path_raster_thorvg_compare_tests PRIVATE
        tessera_gpu tessera_path tessera_golden tessera_rhi_vulkan)
    add_test(NAME path_raster_thorvg_compare COMMAND path_raster_thorvg_compare_tests)
    set_tests_properties(path_raster_thorvg_compare PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # Lavapipe goldens of the same corpus (tests/golden/gpu/path_raster/*.png). The ctest entry is
    # registered on the lavapipe lane only (UNIX, a lavapipe manifest present); the test itself
    # skips on a hardware device and writes only with --update-goldens on a software one.
    add_executable(path_raster_golden_tests
        batched2d/path_raster_golden_tests.cpp)
    target_include_directories(path_raster_golden_tests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/batched2d)
    target_compile_definitions(path_raster_golden_tests PRIVATE
        TESSERA_PATH_RASTER_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/gpu/path_raster")
    target_link_libraries(path_raster_golden_tests PRIVATE
        tessera_gpu tessera_path tessera_harness_image tessera_rhi_vulkan)
    if (UNIX)
        find_file(TESSERA_PATH_RASTER_LAVAPIPE_ICD
            NAMES lvp_icd.x86_64.json lvp_icd.json
            PATHS /usr/share/vulkan/icd.d /etc/vulkan/icd.d)
        if (TESSERA_PATH_RASTER_LAVAPIPE_ICD)
            add_test(NAME path_raster_golden COMMAND path_raster_golden_tests)
            set_tests_properties(path_raster_golden PROPERTIES
                ENVIRONMENT "VK_ICD_FILENAMES=${TESSERA_PATH_RASTER_LAVAPIPE_ICD}"
                SKIP_REGULAR_EXPRESSION "skipped"
                FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
        endif()
    endif()

    # Draw 3D on Vulkan (RHI 1.28, ADR-099 slice 3): the capability derivation and the slice-2
    # contract (rules 1-5) enforced by a real backend, plus the depth accounting. Skips without a
    # Vulkan device.
    add_executable(draw3d_vulkan_tests
        vulkan/draw3d_vulkan_tests.cpp)
    target_include_directories(draw3d_vulkan_tests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/vulkan)
    target_link_libraries(draw3d_vulkan_tests PRIVATE tessera_rhi_vulkan)
    add_test(NAME draw3d_vulkan COMMAND draw3d_vulkan_tests)
    set_tests_properties(draw3d_vulkan PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # Lavapipe goldens for draw 3D (tests/golden/gpu/draw3d/*.png): the per-face cube, the depth
    # order pair and the MSAA 4x cube. The ctest entry is registered on the lavapipe lane only
    # (UNIX, a lavapipe manifest present); the test itself skips on a hardware device and writes
    # only with --update-goldens on a software one.
    add_executable(draw3d_golden_tests
        vulkan/draw3d_golden_tests.cpp)
    target_include_directories(draw3d_golden_tests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/vulkan)
    target_compile_definitions(draw3d_golden_tests PRIVATE
        TESSERA_DRAW3D_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/gpu/draw3d")
    target_link_libraries(draw3d_golden_tests PRIVATE
        tessera_harness_image tessera_rhi_vulkan)
    if (UNIX)
        find_file(TESSERA_DRAW3D_LAVAPIPE_ICD
            NAMES lvp_icd.x86_64.json lvp_icd.json
            PATHS /usr/share/vulkan/icd.d /etc/vulkan/icd.d)
        if (TESSERA_DRAW3D_LAVAPIPE_ICD)
            add_test(NAME draw3d_golden COMMAND draw3d_golden_tests)
            set_tests_properties(draw3d_golden PROPERTIES
                ENVIRONMENT "VK_ICD_FILENAMES=${TESSERA_DRAW3D_LAVAPIPE_ICD}"
                SKIP_REGULAR_EXPRESSION "skipped"
                FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
        endif()

        # Viewer renderer goldens (slice 4): PBR sphere, textured quad, sorted blend. The
        # same lavapipe-only registration as draw3d_golden (UNIX + a lavapipe manifest).
        add_executable(viewer3d_vulkan_tests
            vulkan/viewer3d_vulkan_tests.cpp)
        target_include_directories(viewer3d_vulkan_tests PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/vulkan)
        target_link_libraries(viewer3d_vulkan_tests PRIVATE tessera_rhi_vulkan tessera_viewer3d)
        add_test(NAME viewer3d_vulkan COMMAND viewer3d_vulkan_tests)
        set_tests_properties(viewer3d_vulkan PROPERTIES
            SKIP_REGULAR_EXPRESSION "skipped"
            FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

        add_executable(viewer3d_golden_tests
            vulkan/viewer3d_golden_tests.cpp)
        target_include_directories(viewer3d_golden_tests PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/vulkan)
        target_compile_definitions(viewer3d_golden_tests PRIVATE
            TESSERA_VIEWER3D_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/gpu/viewer3d")
        target_link_libraries(viewer3d_golden_tests PRIVATE
            tessera_harness_image tessera_rhi_vulkan tessera_viewer3d)
        if (TESSERA_DRAW3D_LAVAPIPE_ICD)
            add_test(NAME viewer3d_golden COMMAND viewer3d_golden_tests)
            set_tests_properties(viewer3d_golden PROPERTIES
                ENVIRONMENT "VK_ICD_FILENAMES=${TESSERA_DRAW3D_LAVAPIPE_ICD}"
                SKIP_REGULAR_EXPRESSION "skipped"
                FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
        endif()
    endif()

    # Custom-element offscreen golden (issue #1432 slice 5): a scripted element draws one red
    # triangle through the bridge's own render_tick + probe pipeline on a software device; the
    # test pins the render/composite handshake, not a PNG (the triangle's pixels are covered
    # by draw3d_golden driving the identical pipeline). Same lavapipe-only registration.
    add_executable(custom_element_golden_tests
        vulkan/custom_element_golden_tests.cpp)
    target_include_directories(custom_element_golden_tests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/vulkan)
    target_link_libraries(custom_element_golden_tests PRIVATE
        tessera_element tessera_element_scene tessera_runtime tessera_rhi_vulkan)
    if (UNIX)
        find_file(TESSERA_CUSTOM_ELEMENT_LAVAPIPE_ICD
            NAMES lvp_icd.x86_64.json lvp_icd.json
            PATHS /usr/share/vulkan/icd.d /etc/vulkan/icd.d)
        if (TESSERA_CUSTOM_ELEMENT_LAVAPIPE_ICD)
            add_test(NAME custom_element_golden COMMAND custom_element_golden_tests)
            set_tests_properties(custom_element_golden PROPERTIES
                ENVIRONMENT "VK_ICD_FILENAMES=${TESSERA_CUSTOM_ELEMENT_LAVAPIPE_ICD}"
                SKIP_REGULAR_EXPRESSION "skipped"
                FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
        endif()
    endif()

    # Custom-element add-on shader golden (issue #1137): the real codegen CLI resolves the fixture
    # element's `acme.uvgradient` reference into the add-on shader header's id and SPIR-V arrays,
    # glslc compiles the fixture GLSL at build time, and the element draws through the bridge's own
    # render_tick on lavapipe. Needs the codegen CLI, glslc and a lavapipe manifest; the pixels are
    # pinned in tests/golden/gpu/custom_element_shader/uvquad.png.
    if (NOT CMAKE_CROSSCOMPILING AND TARGET tessera_codegen_cli)
        find_program(TESSERA_CUSTOM_ELEMENT_SHADER_GLSLC NAMES glslc
            HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{VULKAN_SDK}/bin")
        find_file(TESSERA_CUSTOM_ELEMENT_SHADER_LAVAPIPE_ICD
            NAMES lvp_icd.x86_64.json lvp_icd.json
            PATHS /usr/share/vulkan/icd.d /etc/vulkan/icd.d)
        if (TESSERA_CUSTOM_ELEMENT_SHADER_GLSLC AND TESSERA_CUSTOM_ELEMENT_SHADER_LAVAPIPE_ICD)
            set(_ces_fixture ${PROJECT_SOURCE_DIR}/tests/fixtures/add_ons/shader)
            set(_ces_gen ${CMAKE_CURRENT_BINARY_DIR}/custom_element_shader)
            file(GLOB_RECURSE _ces_fixture_files CONFIGURE_DEPENDS "${_ces_fixture}/*")
            set(_ces_spirv "")
            foreach (_stage vert frag)
                set(_ces_out
                    ${_ces_gen}/add_on_shaders/acme.uvgradient/uvquad.${_stage}.spv.inc)
                add_custom_command(
                    OUTPUT ${_ces_out}
                    COMMAND ${CMAKE_COMMAND} -E make_directory
                            ${_ces_gen}/add_on_shaders/acme.uvgradient
                    COMMAND ${TESSERA_CUSTOM_ELEMENT_SHADER_GLSLC} -mfmt=c
                            --target-env=vulkan1.3
                            ${_ces_fixture}/packages/quad/shaders/uvquad.${_stage}
                            -o ${_ces_out}
                    DEPENDS ${_ces_fixture}/packages/quad/shaders/uvquad.${_stage}
                    COMMENT "glslc acme.uvgradient: uvquad.${_stage}"
                    VERBATIM)
                list(APPEND _ces_spirv ${_ces_out})
            endforeach()
            add_custom_target(custom_element_shader_spirv DEPENDS ${_ces_spirv})
            add_custom_command(
                OUTPUT ${_ces_gen}/elements.g.cpp
                       ${_ces_gen}/custom_element_shader_add_on_shaders.hpp
                COMMAND ${CMAKE_COMMAND} -E make_directory ${_ces_gen}
                COMMAND $<TARGET_FILE:tessera_codegen_cli> --write
                        --out ${_ces_gen} --namespace custom_element_shader
                        --root ${_ces_fixture} ${_ces_fixture}/ui/App.tsx
                DEPENDS tessera_codegen_cli ${_ces_fixture_files} ${_ces_spirv}
                COMMENT "Generating the custom-element shader golden fixture"
                VERBATIM)
            add_executable(custom_element_shader_golden_tests
                vulkan/custom_element_shader_golden_tests.cpp
                ${_ces_gen}/elements.g.cpp)
            add_dependencies(custom_element_shader_golden_tests custom_element_shader_spirv)
            target_include_directories(custom_element_shader_golden_tests PRIVATE
                ${CMAKE_CURRENT_SOURCE_DIR}/vulkan
                ${_ces_gen}
                ${_ces_fixture}/packages/quad)
            target_compile_definitions(custom_element_shader_golden_tests PRIVATE
                TESSERA_CUSTOM_ELEMENT_SHADER_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/gpu/custom_element_shader")
            target_link_libraries(custom_element_shader_golden_tests PRIVATE
                tessera_element tessera_element_scene tessera_harness_image tessera_rhi_vulkan)
            add_test(NAME custom_element_shader_golden
                COMMAND custom_element_shader_golden_tests)
            set_tests_properties(custom_element_shader_golden PROPERTIES
                ENVIRONMENT "VK_ICD_FILENAMES=${TESSERA_CUSTOM_ELEMENT_SHADER_LAVAPIPE_ICD}"
                SKIP_REGULAR_EXPRESSION "skipped"
                FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
        endif()
    endif()

    # PathTextureCache with the GPU rasterizer attached: routing, flush_gpu, fallback, eviction of a
    # queued raster. Skips without Vulkan, compute or ThorVG.
    add_executable(path_texture_cache_gpu_tests
        batched2d/path_texture_cache_gpu_tests.cpp)
    target_link_libraries(path_texture_cache_gpu_tests PRIVATE tessera_gpu tessera_path tessera_rhi_vulkan)
    add_test(NAME path_texture_cache_gpu COMMAND path_texture_cache_gpu_tests)
    set_tests_properties(path_texture_cache_gpu PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # RHI 1.3 sampled render target (#254) pixel test: draw a backdrop, break, copy it into a pooled
    # target, blur it horizontally into a second pooled target that samples the copy, then resume
    # and composite the blurred result. Expected pixels come from the CPU glass kernel.
    add_executable(glass_composite_gpu_tests
        batched2d/glass_composite_gpu_tests.cpp)
    target_link_libraries(glass_composite_gpu_tests PRIVATE tessera_gpu tessera_rhi_vulkan)
    add_test(NAME glass_composite_gpu COMMAND glass_composite_gpu_tests)
    set_tests_properties(glass_composite_gpu PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # Glass composite (#244) pixels through the REAL paint path: paint_scene -> Batched2DSink ->
    # Batched2DRenderer -> Vulkan. A uniform backdrop composites to the analytic colour, a red|blue
    # split is compared pixel by pixel against the CPU Gaussian kernel, the half-resolution rule,
    # the rounded clip, opacity fold and blur(0) pass-through are covered, and the run must be
    # validation-clean.
    add_executable(glass_paint_gpu_tests
        batched2d/glass_paint_gpu_tests.cpp)
    target_link_libraries(glass_paint_gpu_tests PRIVATE tessera_style_assign
        tessera_gpu tessera_paint tessera_rhi_vulkan)
    add_test(NAME glass_paint_gpu COMMAND glass_paint_gpu_tests)
    set_tests_properties(glass_paint_gpu PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # Isolated layers (issue #227 slice 2) on a real device: overlapping children composite as one
    # faded image, the flat fallback differs where it must, premultiplied accumulation, nesting and
    # scissor bounds, validation-clean. Skips without a Vulkan device.
    add_executable(layer_gpu_tests
        batched2d/layer_gpu_tests.cpp)
    target_link_libraries(layer_gpu_tests PRIVATE tessera_style_assign tessera_gpu tessera_paint tessera_rhi_vulkan)
    add_test(NAME layer_gpu COMMAND layer_gpu_tests)
    set_tests_properties(layer_gpu PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # `mix-blend-mode` layers (offscreen-layers.md section 5.2g) on a real device: separable
    # modes over a known backdrop, translucent sources, group isolation, the `normal` fallback
    # without the blend pipeline, validation-clean. Skips without a Vulkan device (or a second
    # sampled target, RHI 1.27).
    add_executable(layer_blend_gpu_tests
        batched2d/layer_blend_gpu_tests.cpp)
    target_link_libraries(layer_blend_gpu_tests PRIVATE tessera_style_assign tessera_gpu tessera_paint tessera_rhi_vulkan)
    add_test(NAME layer_blend_gpu COMMAND layer_blend_gpu_tests)
    set_tests_properties(layer_blend_gpu PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # Layer masks (issue #617 slice 2) on a real device: the layer scaled by the mask's alpha, the
    # hole where the mask drew nothing, composition with the group opacity, the unmasked fallback,
    # validation-clean. Skips without a Vulkan device.
    add_executable(layer_mask_gpu_tests
        batched2d/layer_mask_gpu_tests.cpp)
    target_link_libraries(layer_mask_gpu_tests PRIVATE tessera_style_assign tessera_gpu tessera_paint tessera_rhi_vulkan)
    add_test(NAME layer_mask_gpu COMMAND layer_mask_gpu_tests)
    set_tests_properties(layer_mask_gpu PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
    # `mask-composite` (issue #617, RHI 1.21) on a real device: subtract, intersect and exclude of a
    # mask layer against the one below it, opaque and half-alpha, the refusal without the pipelines
    # and recycled targets. Skips without a Vulkan device.
    add_executable(layer_mask_composite_gpu_tests
        batched2d/layer_mask_composite_gpu_tests.cpp)
    target_link_libraries(layer_mask_composite_gpu_tests PRIVATE tessera_gpu tessera_rhi_vulkan)
    add_test(NAME layer_mask_composite_gpu COMMAND layer_mask_composite_gpu_tests)
    set_tests_properties(layer_mask_composite_gpu PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
    # Retained layers (issue #617, offscreen-layers-retention.md) on a real device: a retained frame
    # is byte-identical to the uncached paint across full, damage-clipped and changed frames. Skips
    # without a Vulkan device.
    add_executable(layer_retain_gpu_tests
        batched2d/layer_retain_gpu_tests.cpp)
    target_link_libraries(layer_retain_gpu_tests PRIVATE tessera_style_assign tessera_gpu tessera_paint tessera_rhi_vulkan)
    add_test(NAME layer_retain_gpu COMMAND layer_retain_gpu_tests)
    set_tests_properties(layer_retain_gpu PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
    # Generic layer promotion (issue #1014) on a real device: a promoted frame is byte-identical to the
    # flat frame (AA off) and within one rounding step with AA on; the stale entry is released the frame
    # the node turns dirty. Skips without a Vulkan device.
    add_executable(layer_promotion_gpu_tests
        batched2d/layer_promotion_gpu_tests.cpp)
    target_link_libraries(layer_promotion_gpu_tests PRIVATE tessera_style_assign tessera_gpu tessera_paint tessera_rhi_vulkan)
    add_test(NAME layer_promotion_gpu COMMAND layer_promotion_gpu_tests)
    set_tests_properties(layer_promotion_gpu PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
    # Frame cost of retained layers, retained vs uncached on the null backend and Vulkan. A tool for the
    # measurements in docs/design/gpu/offscreen-layers-retention.md, not a test.
    add_executable(layer_retain_bench
        batched2d/layer_retain_bench.cpp)
    target_link_libraries(layer_retain_bench PRIVATE tessera_style_assign tessera_gpu tessera_paint tessera_rhi_null
                          tessera_rhi_vulkan)
    # ADR-083 phase-0 measurement: full vs partial redraw and the composite copies on a real device.
    # A tool, not a test.
    add_executable(frame_target_measure
        batched2d/frame_target_measure.cpp)
    target_link_libraries(frame_target_measure PRIVATE tessera_style_assign tessera_gpu tessera_paint tessera_rhi_vulkan)
    # Per-fragment gradients (ADR-076) on a real device: every kind against the CPU twin, the ramp
    # rules, transforms, clips, one-draw batching, the table limit and frames in flight. Skips
    # without a Vulkan device.
    add_executable(gradient_gpu_tests
        batched2d/gradient_gpu_tests.cpp
        batched2d/gradient_gpu_transform_checks.cpp)
    target_link_libraries(gradient_gpu_tests PRIVATE tessera_gpu tessera_rhi_vulkan)
    add_test(NAME gradient_gpu COMMAND gradient_gpu_tests)
    set_tests_properties(gradient_gpu PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
    # The per-fragment gradients against Chromium (ADR-076): fifteen scenes through the paint path,
    # shader and banded fallback side by side. Skips without a Vulkan device.
    add_executable(gradient_chromium_gpu_tests
        batched2d/gradient_chromium_gpu_tests.cpp)
    target_include_directories(gradient_chromium_gpu_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/batched2d)
    target_link_libraries(gradient_chromium_gpu_tests PRIVATE tessera_style_assign tessera_gpu tessera_paint tessera_rhi_vulkan)
    add_test(NAME gradient_chromium_gpu COMMAND gradient_chromium_gpu_tests)
    set_tests_properties(gradient_chromium_gpu PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
    # Layer filters (issue #617): blur() and drop-shadow() pixels against the analytic Gaussian,
    # the filter-before-mask order, the paint path, the fallbacks. Skips without a Vulkan device.
    add_executable(layer_filter_gpu_tests
        batched2d/layer_filter_gpu_tests.cpp)
    target_link_libraries(layer_filter_gpu_tests PRIVATE tessera_style_assign tessera_gpu tessera_paint tessera_rhi_vulkan)
    add_test(NAME layer_filter_gpu COMMAND layer_filter_gpu_tests)
    set_tests_properties(layer_filter_gpu PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # The CSS colour filter functions through the real path (issue #617), against Chromium.
    add_executable(layer_color_filter_gpu_tests
        batched2d/layer_color_filter_gpu_tests.cpp)
    target_include_directories(layer_color_filter_gpu_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/fixtures)
    target_link_libraries(layer_color_filter_gpu_tests PRIVATE tessera_style_assign tessera_style_values tessera_gpu tessera_paint tessera_rhi_vulkan)
    add_test(NAME layer_color_filter_gpu COMMAND layer_color_filter_gpu_tests)
    set_tests_properties(layer_color_filter_gpu PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
    # The offscreen layer pool on a real device (issue #617, offscreen-layers.md section 5e): six and
    # twelve sibling masked cards plus blurred cards all mask correctly on two recycled targets, at
    # frame ring depths 1, 2 and 8, validation-clean. Skips without a Vulkan device.
    add_executable(layer_pool_gpu_tests
        batched2d/layer_pool_gpu_tests.cpp)
    target_link_libraries(layer_pool_gpu_tests PRIVATE tessera_gpu tessera_paint tessera_rhi_vulkan)
    add_test(NAME layer_pool_gpu COMMAND layer_pool_gpu_tests)
    set_tests_properties(layer_pool_gpu PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
    # Regression for the Vulkan barrier source scope of a recycled offscreen target (#617): a target a
    # pass sampled is cleared again in the same list, validation-clean with synchronization validation
    # (a TOP_OF_PIPE source scope is a write-after-read hazard). Skips without the validation layer.
    add_executable(layer_recycle_barrier_gpu_tests
        batched2d/layer_recycle_barrier_gpu_tests.cpp)
    target_link_libraries(layer_recycle_barrier_gpu_tests PRIVATE tessera_gpu tessera_rhi_vulkan)
    add_test(NAME layer_recycle_barrier_gpu COMMAND layer_recycle_barrier_gpu_tests)
    set_tests_properties(layer_recycle_barrier_gpu PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # Damage-limited redraw of a filtered node equals a full redraw (the filter dependency walk).
    # Skips without a Vulkan device.
    add_executable(filter_damage_gpu_tests
        batched2d/filter_damage_gpu_tests.cpp)
    target_link_libraries(filter_damage_gpu_tests PRIVATE
        tessera_gpu tessera_paint tessera_frame tessera_layout tessera_runtime tessera_damage
        tessera_golden tessera_rhi_vulkan)
    add_test(NAME filter_damage_gpu COMMAND filter_damage_gpu_tests)
    set_tests_properties(filter_damage_gpu PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # The mask-image lavapipe golden (issue #617): the CPU corpus's `masks` scene through the paint
    # path and the renderer's mask step on a software device, against tests/golden/gpu/mask_image.png
    # and against the CPU twin. The binary builds wherever the Vulkan backend does; the ctest entry is
    # registered on the lavapipe lane only (UNIX, a lavapipe manifest present), and the test itself
    # skips on a hardware device.
    add_executable(layer_mask_golden_tests
        batched2d/layer_mask_golden_tests.cpp
        cpu_wide_mask_scenes.cpp)
    target_include_directories(layer_mask_golden_tests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${PROJECT_SOURCE_DIR}/tools/poc/batched2d)
    target_compile_definitions(layer_mask_golden_tests PRIVATE
        TESSERA_MASK_GOLDEN_PATH="${PROJECT_SOURCE_DIR}/tests/golden/gpu/mask_image.png")
    target_link_libraries(layer_mask_golden_tests PRIVATE tessera_style_assign
        tessera_gpu tessera_paint tessera_software tessera_harness_image tessera_rhi_vulkan)
    if (UNIX)
        find_file(TESSERA_MASK_LAVAPIPE_ICD
            NAMES lvp_icd.x86_64.json lvp_icd.json
            PATHS /usr/share/vulkan/icd.d /etc/vulkan/icd.d)
        if (TESSERA_MASK_LAVAPIPE_ICD)
            add_test(NAME layer_mask_golden COMMAND layer_mask_golden_tests)
            set_tests_properties(layer_mask_golden PROPERTIES
                ENVIRONMENT "VK_ICD_FILENAMES=${TESSERA_MASK_LAVAPIPE_ICD}"
                SKIP_REGULAR_EXPRESSION "skipped"
                FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
        endif()
    endif()

    # The `mix-blend-mode` lavapipe golden (offscreen-layers.md section 5.2g): five blended rows
    # through the paint path and the renderer's blend composite on a software device, against
    # tests/golden/gpu/mix_blend.png and against the CPU twin. The binary builds wherever the
    # Vulkan backend does; the ctest entry is registered on the lavapipe lane only (UNIX, a
    # lavapipe manifest present), and the test itself skips on a hardware device.
    add_executable(layer_blend_golden_tests
        batched2d/layer_blend_golden_tests.cpp)
    target_include_directories(layer_blend_golden_tests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${PROJECT_SOURCE_DIR}/tools/poc/batched2d)
    target_compile_definitions(layer_blend_golden_tests PRIVATE
        TESSERA_BLEND_GOLDEN_PATH="${PROJECT_SOURCE_DIR}/tests/golden/gpu/mix_blend.png")
    target_link_libraries(layer_blend_golden_tests PRIVATE tessera_style_assign
        tessera_gpu tessera_paint tessera_software tessera_harness_image tessera_rhi_vulkan)
    if (UNIX)
        find_file(TESSERA_BLEND_LAVAPIPE_ICD
            NAMES lvp_icd.x86_64.json lvp_icd.json
            PATHS /usr/share/vulkan/icd.d /etc/vulkan/icd.d)
        if (TESSERA_BLEND_LAVAPIPE_ICD)
            add_test(NAME layer_blend_golden COMMAND layer_blend_golden_tests)
            set_tests_properties(layer_blend_golden PROPERTIES
                ENVIRONMENT "VK_ICD_FILENAMES=${TESSERA_BLEND_LAVAPIPE_ICD}"
                SKIP_REGULAR_EXPRESSION "skipped"
                FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
        endif()
    endif()

    # The built-in view-transition compositor golden (docs/specs/view-transitions-v1.md sections
    # 6 and 12, issue #1810): crossfade, circle-reveal (SDF clip), wipe and slide at fixed progress
    # on a software Vulkan device, against tests/golden/gpu/view_transition_compositor.png. The
    # binary builds wherever the Vulkan backend does; the ctest entry is registered on the
    # lavapipe lane only (UNIX, a lavapipe manifest present), and the test itself skips on a
    # hardware device.
    add_executable(view_transition_golden_tests
        batched2d/view_transition_golden_tests.cpp)
    target_compile_definitions(view_transition_golden_tests PRIVATE
        TESSERA_VIEW_TRANSITION_GOLDEN_PATH="${PROJECT_SOURCE_DIR}/tests/golden/gpu/view_transition_compositor.png")
    target_link_libraries(view_transition_golden_tests PRIVATE
        tessera_gpu tessera_animation tessera_harness_image tessera_rhi_vulkan)
    if (UNIX)
        find_file(TESSERA_VT_LAVAPIPE_ICD
            NAMES lvp_icd.x86_64.json lvp_icd.json
            PATHS /usr/share/vulkan/icd.d /etc/vulkan/icd.d)
        if (TESSERA_VT_LAVAPIPE_ICD)
            add_test(NAME view_transition_golden COMMAND view_transition_golden_tests)
            set_tests_properties(view_transition_golden PROPERTIES
                ENVIRONMENT "VK_ICD_FILENAMES=${TESSERA_VT_LAVAPIPE_ICD}"
                SKIP_REGULAR_EXPRESSION "skipped"
                FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
        endif()
    endif()

    # Shared-element view-transition lavapipe golden and headless assertions (ADR-139,
    # element-transitions-v1, issue #1811): paired, only-old, only-new, fit-contain, common-ancestor
    # clip, developer ::view-transition-group overrides and dark/2x/RTL variants at progress
    # 0/0.25/0.5/0.75/1.0.
    add_executable(shared_element_golden_tests
        batched2d/shared_element_golden_tests.cpp
        batched2d/shared_element_golden_support.hpp)
    target_compile_definitions(shared_element_golden_tests PRIVATE
        TESSERA_SHARED_ELEMENT_GOLDEN_PATH="${PROJECT_SOURCE_DIR}/tests/golden/gpu/shared_element_view_transition.png")
    target_link_libraries(shared_element_golden_tests PRIVATE
        tessera_app tessera_gpu tessera_animation tessera_paint tessera_harness_image
        tessera_rhi_vulkan)
    if (UNIX)
        find_file(TESSERA_SHARED_ELEMENT_LAVAPIPE_ICD
            NAMES lvp_icd.x86_64.json lvp_icd.json
            PATHS /usr/share/vulkan/icd.d /etc/vulkan/icd.d)
        if (TESSERA_SHARED_ELEMENT_LAVAPIPE_ICD)
            add_test(NAME shared_element_golden COMMAND shared_element_golden_tests)
            set_tests_properties(shared_element_golden PROPERTIES
                ENVIRONMENT "VK_ICD_FILENAMES=${TESSERA_SHARED_ELEMENT_LAVAPIPE_ICD}"
                SKIP_REGULAR_EXPRESSION "skipped"
                FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
        endif()
    endif()

    # The rounded CPU twin against the renderer, hard and anti-aliased edges (issue #617). Skips
    # without a software Vulkan device.
    add_executable(rounded_twin_gpu_tests
        batched2d/rounded_twin_gpu_tests.cpp
        cpu_wide_rounded_scenes.cpp)
    target_include_directories(rounded_twin_gpu_tests PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${PROJECT_SOURCE_DIR}/tools/poc/batched2d)
    target_link_libraries(rounded_twin_gpu_tests PRIVATE tessera_style_assign
        tessera_gpu tessera_paint tessera_software tessera_rhi_vulkan)
    add_test(NAME rounded_twin_gpu COMMAND rounded_twin_gpu_tests)
    set_tests_properties(rounded_twin_gpu PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # Screen-space SDF edges and rounded-clip AA (display-aware-rendering.md S2 and S4).
    add_executable(aa_edge_tests
        batched2d/aa_edge_tests.cpp)
    target_link_libraries(aa_edge_tests PRIVATE tessera_gpu tessera_rhi_vulkan)
    add_test(NAME aa_edge COMMAND aa_edge_tests)
    set_tests_properties(aa_edge PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    add_executable(msaa_tests
        batched2d/msaa_tests.cpp)
    target_link_libraries(msaa_tests PRIVATE tessera_gpu tessera_rhi_vulkan)
    add_test(NAME msaa COMMAND msaa_tests)
    set_tests_properties(msaa PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # `background-clip: text` over a gradient and a url() image: the background shows inside the
    # glyphs only, checked against the text's own coverage. Skips without a Vulkan device.
    add_executable(paint_background_clip_gpu_tests
        text/paint_background_clip_tests.cpp)
    tessera_embed_assets(paint_background_clip_gpu_tests
        MANIFEST ${PROJECT_SOURCE_DIR}/tests/fixtures/assets/images.manifest
        NAMESPACE tessera::ui::paint::background_clip_gpu_fixtures)
    target_link_libraries(paint_background_clip_gpu_tests PRIVATE tessera_style_assign
        tessera_paint tessera_image tessera_asset_image tessera_text_render tessera_gpu
        tessera_rhi_vulkan)
    add_test(NAME background_clip_text_gpu
        COMMAND paint_background_clip_gpu_tests "${TESSERA_FONT_FIXTURE}")
    set_tests_properties(background_clip_text_gpu PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # `mask-image: url()`: the image's alpha masks the node, placed by mask-size/position/repeat.
    # Skips without a Vulkan device.
    add_executable(paint_mask_url_gpu_tests
        text/paint_mask_url_tests.cpp)
    tessera_embed_assets(paint_mask_url_gpu_tests
        MANIFEST ${PROJECT_SOURCE_DIR}/tests/fixtures/assets/mask.manifest
        NAMESPACE tessera::ui::paint::mask_url_gpu_fixtures)
    target_link_libraries(paint_mask_url_gpu_tests PRIVATE tessera_style_assign
        tessera_paint tessera_image tessera_asset_image tessera_text_render tessera_gpu
        tessera_rhi_vulkan)
    add_test(NAME mask_image_url_gpu COMMAND paint_mask_url_gpu_tests)
    set_tests_properties(mask_image_url_gpu PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    add_executable(paint_text_gpu_tests
        text/paint_text_tests.cpp)
    target_link_libraries(paint_text_gpu_tests PRIVATE tessera_style_assign
        tessera_paint tessera_text_render tessera_gpu tessera_rhi_vulkan)
    add_test(NAME paint_text_gpu COMMAND paint_text_gpu_tests "${TESSERA_FONT_FIXTURE}")
    set_tests_properties(paint_text_gpu PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
    # Pixel golden of an inline IME preedit with text after the caret (#1894). Built everywhere;
    # registered on the lavapipe lane only (UNIX), and it skips on hardware devices (ADR-009).
    add_executable(paint_text_preedit_golden_tests
        text/paint_text_preedit_golden_tests.cpp)
    target_compile_definitions(paint_text_preedit_golden_tests PRIVATE
        TESSERA_PREEDIT_GOLDEN_PATH="${PROJECT_SOURCE_DIR}/tests/golden/baseline/paint_text_preedit/inline_suffix.png")
    target_link_libraries(paint_text_preedit_golden_tests PRIVATE tessera_style_assign
        tessera_paint tessera_text_render tessera_gpu tessera_rhi_vulkan tessera_harness_image)
    if (UNIX)
        find_file(TESSERA_PREEDIT_LAVAPIPE_ICD
            NAMES lvp_icd.x86_64.json lvp_icd.json
            PATHS /usr/share/vulkan/icd.d /etc/vulkan/icd.d)
        if (TESSERA_PREEDIT_LAVAPIPE_ICD)
            add_test(NAME paint_text_preedit_golden
                COMMAND paint_text_preedit_golden_tests "${TESSERA_FONT_FIXTURE}")
            set_tests_properties(paint_text_preedit_golden PROPERTIES
                ENVIRONMENT "VK_ICD_FILENAMES=${TESSERA_PREEDIT_LAVAPIPE_ICD}"
                SKIP_REGULAR_EXPRESSION "skipped"
                FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
        endif()
    endif()

    add_executable(paint_gradient_gpu_tests
        paint_gradient_tests.cpp)
    target_include_directories(paint_gradient_gpu_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tools/poc/batched2d)
    target_link_libraries(paint_gradient_gpu_tests PRIVATE tessera_style_assign
        tessera_paint tessera_text_render tessera_gpu tessera_rhi_vulkan tessera_software)
    add_test(NAME paint_gradient_gpu COMMAND paint_gradient_gpu_tests)
    set_tests_properties(paint_gradient_gpu PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    add_executable(flow_pattern_uv_gpu_tests
        flow_pattern_uv_tests.cpp)
    target_link_libraries(flow_pattern_uv_gpu_tests PRIVATE
        tessera_paint tessera_gpu tessera_rhi_vulkan tessera_image tessera_assets tessera_stb)
    add_test(NAME flow_pattern_uv_gpu COMMAND flow_pattern_uv_gpu_tests)
    set_tests_properties(flow_pattern_uv_gpu PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    add_executable(paint_bidi_gpu_tests
        text/paint_bidi_tests.cpp)
    target_link_libraries(paint_bidi_gpu_tests PRIVATE tessera_style_assign
        tessera_paint tessera_text_render tessera_gpu tessera_rhi_vulkan)
    add_test(NAME paint_bidi_gpu
        COMMAND paint_bidi_gpu_tests "${TESSERA_BIDI_FONT_FIXTURE}")
    set_tests_properties(paint_bidi_gpu PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    add_executable(damage_present_tests
        batched2d/damage_present_tests.cpp)
    target_link_libraries(damage_present_tests PRIVATE
        tessera_gpu tessera_paint tessera_text_render tessera_frame tessera_runtime
        tessera_rhi_vulkan)
    add_test(NAME damage_present
        COMMAND damage_present_tests "${TESSERA_FONT_FIXTURE}")
    set_tests_properties(damage_present PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    add_executable(damage_min_tests
        batched2d/damage_min_tests.cpp)
    target_link_libraries(damage_min_tests PRIVATE tessera_style_assign
        tessera_gpu tessera_paint tessera_rhi_vulkan)
    add_test(NAME damage_min COMMAND damage_min_tests)
    set_tests_properties(damage_min PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    add_executable(vulkan_surface_format_tests
        vulkan/vulkan_surface_format_tests.cpp)
    target_include_directories(vulkan_surface_format_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/src/rendering/backend/vulkan/src)
    target_link_libraries(vulkan_surface_format_tests PRIVATE tessera_rhi)
    add_test(NAME vulkan_surface_format COMMAND vulkan_surface_format_tests)

    add_executable(vulkan_srgb_tests
        vulkan/vulkan_srgb_tests.cpp)
    target_link_libraries(vulkan_srgb_tests PRIVATE tessera_gpu tessera_rhi_vulkan)
    add_test(NAME vulkan_srgb COMMAND vulkan_srgb_tests)

    # D7: fault-injection seam + internal device header, no platform surface needed.
    add_executable(vulkan_device_loss_tests
        vulkan/vulkan_device_loss_tests.cpp)
    target_link_libraries(vulkan_device_loss_tests PRIVATE tessera_gpu tessera_rhi_vulkan)
    target_include_directories(vulkan_device_loss_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/src/rendering/backend/vulkan/src
        ${PROJECT_SOURCE_DIR}/third_party/volk
        ${PROJECT_SOURCE_DIR}/third_party/vma)
    target_compile_definitions(vulkan_device_loss_tests PRIVATE VK_NO_PROTOTYPES)
    if (WIN32)
        # Matches tessera_rhi_vulkan; the internal device layout depends on the WSI guards.
        target_compile_definitions(vulkan_device_loss_tests PRIVATE VK_USE_PLATFORM_WIN32_KHR)
    elseif (TESSERA_X11_FOUND)
        target_compile_definitions(vulkan_device_loss_tests PRIVATE VK_USE_PLATFORM_XLIB_KHR)
        target_link_libraries(vulkan_device_loss_tests PRIVATE X11::X11)
    endif()
    add_test(NAME vulkan_device_loss COMMAND vulkan_device_loss_tests)
    # Any "[vulkan] ..." line is a validation warning/error and fails the test.
    set_tests_properties(vulkan_device_loss PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    add_executable(vulkan_device_recovery_loop_tests
        vulkan/vulkan_device_recovery_loop_tests.cpp)
    target_link_libraries(vulkan_device_recovery_loop_tests PRIVATE
        tessera_gpu tessera_rhi_vulkan tessera_runtime)
    target_include_directories(vulkan_device_recovery_loop_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/src/rendering/backend/vulkan/src
        ${PROJECT_SOURCE_DIR}/third_party/volk
        ${PROJECT_SOURCE_DIR}/third_party/vma)
    target_compile_definitions(vulkan_device_recovery_loop_tests PRIVATE VK_NO_PROTOTYPES)
    if (WIN32)
        target_compile_definitions(vulkan_device_recovery_loop_tests PRIVATE
            VK_USE_PLATFORM_WIN32_KHR)
    elseif (TESSERA_X11_FOUND)
        target_compile_definitions(vulkan_device_recovery_loop_tests PRIVATE
            VK_USE_PLATFORM_XLIB_KHR)
        target_link_libraries(vulkan_device_recovery_loop_tests PRIVATE X11::X11)
    endif()
    add_test(NAME vulkan_device_recovery_loop COMMAND vulkan_device_recovery_loop_tests)
    set_tests_properties(vulkan_device_recovery_loop PROPERTIES
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    add_executable(present_hardening_tests
        vulkan/present_hardening_tests.cpp)
    target_link_libraries(present_hardening_tests PRIVATE
        tessera_gpu tessera_text_render tessera_rhi_vulkan tessera_runtime)
    target_include_directories(present_hardening_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/src/rendering/backend/vulkan/src
        ${PROJECT_SOURCE_DIR}/third_party/volk
        ${PROJECT_SOURCE_DIR}/third_party/vma)
    target_compile_definitions(present_hardening_tests PRIVATE VK_NO_PROTOTYPES)
    if (WIN32)
        target_compile_definitions(present_hardening_tests PRIVATE VK_USE_PLATFORM_WIN32_KHR)
    elseif (TESSERA_X11_FOUND)
        target_compile_definitions(present_hardening_tests PRIVATE VK_USE_PLATFORM_XLIB_KHR)
        target_link_libraries(present_hardening_tests PRIVATE X11::X11)
    endif()
    add_test(NAME present_hardening
        COMMAND present_hardening_tests "${TESSERA_FONT_FIXTURE}")
    set_tests_properties(present_hardening PROPERTIES
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    add_executable(vulkan_texture_churn_tests
        vulkan/vulkan_texture_churn_tests.cpp)
    target_link_libraries(vulkan_texture_churn_tests PRIVATE tessera_rhi_vulkan)
    add_test(NAME vulkan_texture_churn COMMAND vulkan_texture_churn_tests)

    add_executable(vulkan_descriptor_pool_growth_tests
        vulkan/vulkan_descriptor_pool_growth_tests.cpp)
    target_link_libraries(vulkan_descriptor_pool_growth_tests PRIVATE tessera_rhi_vulkan)
    add_test(NAME vulkan_descriptor_pool_growth COMMAND vulkan_descriptor_pool_growth_tests)

    # RHI 1.30 pipeline cache blob (ADR-144, issue #1860).
    add_executable(vulkan_pipeline_cache_tests
        vulkan/vulkan_pipeline_cache_tests.cpp)
    target_link_libraries(vulkan_pipeline_cache_tests PRIVATE tessera_rhi_vulkan tessera_testing)
    add_test(NAME vulkan_pipeline_cache COMMAND vulkan_pipeline_cache_tests)
    set_tests_properties(vulkan_pipeline_cache PROPERTIES
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    add_executable(vulkan_device_selection_tests
        vulkan/vulkan_device_selection_tests.cpp)
    target_include_directories(vulkan_device_selection_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/src/rendering/backend/vulkan/src
        ${PROJECT_SOURCE_DIR}/include)
    add_test(NAME vulkan_device_selection COMMAND vulkan_device_selection_tests)

    add_executable(vulkan_create_failure_tests
        vulkan/vulkan_create_failure_tests.cpp)
    target_link_libraries(vulkan_create_failure_tests PRIVATE tessera_rhi_vulkan)
    add_test(NAME vulkan_create_failure COMMAND vulkan_create_failure_tests)

    add_executable(vulkan_async_upload_tests
        vulkan/vulkan_async_upload_tests.cpp)
    target_link_libraries(vulkan_async_upload_tests PRIVATE tessera_rhi_vulkan)
    add_test(NAME vulkan_async_upload COMMAND vulkan_async_upload_tests)
    set_tests_properties(vulkan_async_upload PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # RHI 1.16 compute (issue #683): a dispatch, a barrier and a readback copy on a real device. The
    # probe shader is compiled by this rule alone, so it needs no shader-manifest entry.
    if (Vulkan_GLSLC_EXECUTABLE)
        set(TESSERA_COMPUTE_PROBE_HEADER ${CMAKE_CURRENT_BINARY_DIR}/generated/compute_probe_comp_spv.h)
        add_custom_command(
            OUTPUT ${TESSERA_COMPUTE_PROBE_HEADER}
            COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/generated
            COMMAND ${Vulkan_GLSLC_EXECUTABLE} -mfmt=c --target-env=vulkan1.3
                    ${CMAKE_CURRENT_SOURCE_DIR}/rhi/compute_probe.comp -o ${TESSERA_COMPUTE_PROBE_HEADER}
            DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/rhi/compute_probe.comp
            COMMENT "glslc compute_probe.comp"
            VERBATIM)
        add_executable(compute_dispatch_tests
            rhi/compute_dispatch_tests.cpp ${TESSERA_COMPUTE_PROBE_HEADER})
        target_include_directories(compute_dispatch_tests PRIVATE
            ${CMAKE_CURRENT_BINARY_DIR}/generated)
        target_link_libraries(compute_dispatch_tests PRIVATE tessera_rhi_vulkan tessera_rhi_null)
        add_test(NAME compute_dispatch COMMAND compute_dispatch_tests)
        set_tests_properties(compute_dispatch PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

        # RHI 1.18 conformance kernels (issue #684): indirect dispatch, buffer atomics, a shared-memory
        # prefix sum, with exact expected output. Same rule as the probe: no manifest entry.
        set(TESSERA_COMPUTE_CONFORMANCE_HEADER
            ${CMAKE_CURRENT_BINARY_DIR}/generated/compute_conformance_comp_spv.h)
        add_custom_command(
            OUTPUT ${TESSERA_COMPUTE_CONFORMANCE_HEADER}
            COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/generated
            COMMAND ${Vulkan_GLSLC_EXECUTABLE} -mfmt=c --target-env=vulkan1.3
                    ${CMAKE_CURRENT_SOURCE_DIR}/rhi/compute_conformance.comp
                    -o ${TESSERA_COMPUTE_CONFORMANCE_HEADER}
            DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/rhi/compute_conformance.comp
            COMMENT "glslc compute_conformance.comp"
            VERBATIM)
        add_executable(compute_conformance_tests
            rhi/compute_conformance_tests.cpp ${TESSERA_COMPUTE_CONFORMANCE_HEADER})
        target_include_directories(compute_conformance_tests PRIVATE
            ${CMAKE_CURRENT_BINARY_DIR}/generated)
        target_link_libraries(compute_conformance_tests PRIVATE tessera_rhi_vulkan tessera_rhi_null)
        add_test(NAME compute_conformance COMMAND compute_conformance_tests)
        set_tests_properties(compute_conformance PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
    endif()

    add_executable(vulkan_async_submit_tests
        vulkan/vulkan_async_submit_tests.cpp)
    target_link_libraries(vulkan_async_submit_tests PRIVATE tessera_rhi_vulkan)
    add_test(NAME vulkan_async_submit COMMAND vulkan_async_submit_tests)
    # The device prints validation warnings/errors as "[vulkan] ..."; any of them is a failure.
    set_tests_properties(vulkan_async_submit PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # Seam validation parity (#1492, #1493): copy_target_to_buffer refuses a non-Readback or
    # undersized buffer, and create_texture refuses a row pitch shorter than one image row, before
    # either records an out-of-bounds Vulkan command. Skips without a Vulkan device.
    add_executable(vulkan_seam_validation_tests
        vulkan/vulkan_seam_validation_tests.cpp)
    target_link_libraries(vulkan_seam_validation_tests PRIVATE tessera_rhi_vulkan)
    add_test(NAME vulkan_seam_validation COMMAND vulkan_seam_validation_tests)
    set_tests_properties(vulkan_seam_validation PROPERTIES
        SKIP_REGULAR_EXPRESSION "vulkan_seam_validation: skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # RHI 1.31 abstract resource transitions (ADR-146, issue #1854) on Vulkan: barriers around a
    # render pass, before == after no-op, and refusals, all with zero validation errors.
    add_executable(resource_state_vulkan_tests
        vulkan/resource_state_vulkan_tests.cpp)
    target_link_libraries(resource_state_vulkan_tests PRIVATE tessera_rhi_vulkan)
    add_test(NAME resource_state_vulkan COMMAND resource_state_vulkan_tests)
    set_tests_properties(resource_state_vulkan PROPERTIES
        SKIP_REGULAR_EXPRESSION "resource_state_vulkan: skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # GPU pixel-format conversion and debayer (issue #1836) against a CPU reference, and a 100 MP
    # Bayer16 frame, under validation. Skips without a Vulkan device.
    add_executable(frame_convert_vulkan_tests
        frames/frame_convert_vulkan_tests.cpp)
    target_link_libraries(frame_convert_vulkan_tests PRIVATE
        tessera_frames_upload tessera_gpu tessera_rhi_vulkan)
    add_test(NAME frame_convert_vulkan COMMAND frame_convert_vulkan_tests)
    set_tests_properties(frame_convert_vulkan PROPERTIES
        SKIP_REGULAR_EXPRESSION "frame_convert_vulkan: skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # Frame graph execution on Vulkan (ADR-146, issue #1854): executor-managed grouped render pass,
    # lowered per-pass/terminal transitions and pixel readback, validation and sync-validation clean.
    add_executable(frame_graph_vulkan_tests
        vulkan/frame_graph_vulkan_tests.cpp)
    target_link_libraries(frame_graph_vulkan_tests PRIVATE tessera_frame_graph tessera_rhi_vulkan)
    add_test(NAME frame_graph_vulkan COMMAND frame_graph_vulkan_tests)
    set_tests_properties(frame_graph_vulkan PROPERTIES
        SKIP_REGULAR_EXPRESSION "frame_graph_vulkan: skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # Per-pass GPU timestamps on Vulkan/lavapipe (ADR-146 landing 6, issue #1854): the frame pair
    # and the per-pass ring arm, submit, and read nonzero intervals without waiting. Skips without
    # a Vulkan device or usable timestamp queries.
    add_executable(frame_graph_diagnostics_vulkan_tests
        vulkan/frame_graph_diagnostics_vulkan_tests.cpp)
    target_link_libraries(frame_graph_diagnostics_vulkan_tests PRIVATE
        tessera_frame_graph tessera_rhi_vulkan tessera_diagnostics)
    add_test(NAME frame_graph_diagnostics_vulkan
        COMMAND frame_graph_diagnostics_vulkan_tests)
    set_tests_properties(frame_graph_diagnostics_vulkan PROPERTIES
        SKIP_REGULAR_EXPRESSION "frame_graph_diagnostics_vulkan: skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
endif()

# Metal compute (issue #946): the same kernels and exact results as compute_conformance, from the
# hand-written MSL twin. Skips with a named reason without a Metal device or the MSL table.
if (TARGET tessera_rhi_metal)
    add_executable(compute_conformance_metal_tests
        rhi/compute_conformance_metal_tests.cpp)
    target_link_libraries(compute_conformance_metal_tests PRIVATE tessera_rhi_metal)
    add_test(NAME compute_conformance_metal COMMAND compute_conformance_metal_tests)
    set_tests_properties(compute_conformance_metal PROPERTIES
        SKIP_REGULAR_EXPRESSION "compute_conformance_metal: skipped")

    # RHI 1.7 texture array on Metal: one draw for a scene that alternates two textures, byte
    # identical to the one-set path, each page its own colour.
    add_executable(texture_array_metal_tests
        batched2d/texture_array_metal_tests.cpp)
    target_link_libraries(texture_array_metal_tests PRIVATE tessera_gpu tessera_rhi_metal)
    add_test(NAME texture_array_metal COMMAND texture_array_metal_tests)
    set_tests_properties(texture_array_metal PROPERTIES SKIP_REGULAR_EXPRESSION "skipped")

    # RHI 1.17 copy_buffer_to_texture on Metal, read back through the pipeline (staging and storage
    # sources, pitch and offset, ordering, misuse). The Vulkan twin is buffer_texture_copy.
    add_executable(buffer_texture_copy_metal_tests
        batched2d/buffer_texture_copy_metal_tests.cpp)
    target_link_libraries(buffer_texture_copy_metal_tests PRIVATE tessera_gpu tessera_rhi_metal)
    add_test(NAME buffer_texture_copy_metal COMMAND buffer_texture_copy_metal_tests)
    set_tests_properties(buffer_texture_copy_metal PROPERTIES SKIP_REGULAR_EXPRESSION "skipped")
endif()

if (WIN32 AND TARGET tessera_rhi_vulkan)
    add_executable(vulkan_swapchain_tests
        vulkan/vulkan_swapchain_tests.cpp)

    target_compile_definitions(vulkan_swapchain_tests PRIVATE VK_USE_PLATFORM_WIN32_KHR)
    target_include_directories(vulkan_swapchain_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/src/rendering/backend/vulkan/src
        ${PROJECT_SOURCE_DIR}/third_party/volk
        ${PROJECT_SOURCE_DIR}/third_party/vma)
    target_link_libraries(vulkan_swapchain_tests PRIVATE
        tessera_gpu
        tessera_rhi_vulkan
        tessera_hal_window
        tessera_hal_platform)

    add_test(NAME vulkan_swapchain COMMAND vulkan_swapchain_tests)
    set_tests_properties(vulkan_swapchain PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    add_executable(vulkan_swapchain_async_tests
        vulkan/vulkan_swapchain_async_tests.cpp)
    target_link_libraries(vulkan_swapchain_async_tests PRIVATE
        tessera_gpu
        tessera_rhi_vulkan
        tessera_hal_window
        tessera_hal_platform)
    add_test(NAME vulkan_swapchain_async COMMAND vulkan_swapchain_async_tests)
    set_tests_properties(vulkan_swapchain_async PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
endif()

if (TESSERA_X11_FOUND AND TARGET tessera_rhi_vulkan AND TARGET tessera_hal_window)
    add_executable(vulkan_swapchain_x11_tests
        vulkan/vulkan_swapchain_x11_tests.cpp)

    target_compile_definitions(vulkan_swapchain_x11_tests PRIVATE VK_USE_PLATFORM_XLIB_KHR)
    target_include_directories(vulkan_swapchain_x11_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/src/rendering/backend/vulkan/src
        ${PROJECT_SOURCE_DIR}/third_party/volk
        ${PROJECT_SOURCE_DIR}/third_party/vma)
    target_link_libraries(vulkan_swapchain_x11_tests PRIVATE
        tessera_gpu
        tessera_rhi_vulkan
        tessera_hal_window
        tessera_hal_platform
        X11::X11)

    add_test(NAME vulkan_swapchain_x11 COMMAND vulkan_swapchain_x11_tests)
    set_tests_properties(vulkan_swapchain_x11 PROPERTIES FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
endif()

# Wayland presentation smoke (issue #155): creates the window, a Vulkan device bound to the Wayland
# surface family, a swapchain on the wl_surface, presents one frame and tears down. Skips with a
# diagnostic where there is no compositor (WAYLAND_DISPLAY unset/unreachable), no Vulkan device or
# no VK_KHR_wayland_surface in the driver; verified headless under weston + lavapipe.
if (TESSERA_WAYLAND_FOUND AND TARGET tessera_rhi_vulkan AND TARGET tessera_hal_window)
    add_executable(vulkan_swapchain_wayland_tests
        vulkan/vulkan_swapchain_wayland_tests.cpp)

    target_compile_definitions(vulkan_swapchain_wayland_tests PRIVATE VK_USE_PLATFORM_WAYLAND_KHR)
    target_include_directories(vulkan_swapchain_wayland_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/src/rendering/backend/vulkan/src
        ${PROJECT_SOURCE_DIR}/third_party/volk
        ${PROJECT_SOURCE_DIR}/third_party/vma
        ${TESSERA_WAYLAND_CLIENT_INCLUDE_DIRS})
    target_link_libraries(vulkan_swapchain_wayland_tests PRIVATE
        tessera_gpu
        tessera_rhi_vulkan
        tessera_hal_window
        tessera_hal_platform
        ${TESSERA_WAYLAND_CLIENT_LIBRARIES})
    target_link_directories(vulkan_swapchain_wayland_tests PRIVATE
        ${TESSERA_WAYLAND_CLIENT_LIBRARY_DIRS})

    add_test(NAME vulkan_swapchain_wayland COMMAND vulkan_swapchain_wayland_tests)
    set_tests_properties(vulkan_swapchain_wayland PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # The OS-compositor layer producer end to end on Wayland (ADR-146 section 7, #1854): create a
    # layer on the window's wl_surface, build its swapchain through the producer, acquire, render a
    # frame into the layer image and present it, then let the layer commit its synchronized
    # subsurface. Skips where no compositor/Vulkan Wayland surface exists.
    add_executable(compositor_layer_producer_wayland_tests
        vulkan/compositor_layer_producer_wayland_tests.cpp)
    target_include_directories(compositor_layer_producer_wayland_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/include
        ${TESSERA_WAYLAND_CLIENT_INCLUDE_DIRS})
    target_link_libraries(compositor_layer_producer_wayland_tests PRIVATE
        tessera_rhi_vulkan
        tessera_hal_window
        tessera_hal_platform
        ${TESSERA_WAYLAND_CLIENT_LIBRARIES})
    target_link_directories(compositor_layer_producer_wayland_tests PRIVATE
        ${TESSERA_WAYLAND_CLIENT_LIBRARY_DIRS})
    add_test(NAME compositor_layer_producer_wayland
        COMMAND compositor_layer_producer_wayland_tests)
    set_tests_properties(compositor_layer_producer_wayland PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")
endif()

# App-window driver: windowless capture parity and the hidden-window present smoke. The library is
# host-only (Vulkan + platform window); the tests skip where those are unavailable.
if (TARGET tessera_app_window)
    # ADR-145 (issue #1860): the driver's pipeline cache composition, on the null device.
    add_executable(pipeline_cache_service_tests
        pipeline_cache_service_tests.cpp)
    target_include_directories(pipeline_cache_service_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/app)
    target_compile_definitions(pipeline_cache_service_tests PRIVATE
        TESSERA_PIPELINE_CACHE_SCRATCH_DIR="${PROJECT_BINARY_DIR}/pipeline-cache-scratch")
    target_link_libraries(pipeline_cache_service_tests PRIVATE
        tessera_app_window tessera_appfw_storage tessera_rhi_null tessera_testing)
    add_test(NAME pipeline_cache_service COMMAND pipeline_cache_service_tests)

    add_executable(app_window_capture_tests
        app_window_capture_tests.cpp)
    target_compile_definitions(app_window_capture_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_capture_tests PRIVATE tessera_app_window)
    add_test(NAME app_window_capture COMMAND app_window_capture_tests)
    set_tests_properties(app_window_capture PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")

    # CSS animation/transition contact-sheet goldens (issue #1312): fixed-instant frames of the
    # motion sample scene and one row per interpolation kind, tiled into one PNG per sheet so a
    # failing cell names the instant. Lavapipe lane only, like style_remainder above.
    add_executable(animation_contact_sheet_tests
        animation_contact_sheet_tests.cpp)
    target_compile_definitions(animation_contact_sheet_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf"
        TESSERA_ANIMATION_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/gpu/animation")
    target_link_libraries(animation_contact_sheet_tests PRIVATE tessera_app_window tessera_golden tessera_stb)
    if (UNIX)
        find_file(TESSERA_ANIMATION_LAVAPIPE_ICD
            NAMES lvp_icd.x86_64.json lvp_icd.json
            PATHS /usr/share/vulkan/icd.d /etc/vulkan/icd.d)
        if (TESSERA_ANIMATION_LAVAPIPE_ICD)
            add_test(NAME animation_contact_sheet COMMAND animation_contact_sheet_tests)
            set_tests_properties(animation_contact_sheet PROPERTIES
                ENVIRONMENT "VK_ICD_FILENAMES=${TESSERA_ANIMATION_LAVAPIPE_ICD}"
                SKIP_REGULAR_EXPRESSION "skipped")
        endif()
    endif()

    # Layout-animation lavapipe golden (element-transitions-v1 section 3.7, issue #1809): removal
    # and keyed-reorder FLIPs, size grow/collapse with sibling reflow, and low power (position kept,
    # size snapped) at fixed 50 ms ticks. Lavapipe lane only, like the sheets above.
    add_executable(layout_animation_golden_tests
        layout_animation_golden_tests.cpp)
    target_compile_definitions(layout_animation_golden_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf"
        TESSERA_LAYOUT_ANIMATION_GOLDEN_PATH="${PROJECT_SOURCE_DIR}/tests/golden/gpu/layout_animation.png")
    target_link_libraries(layout_animation_golden_tests PRIVATE
        tessera_app_window tessera_golden tessera_stb)
    if (UNIX)
        find_file(TESSERA_LAYOUT_ANIMATION_LAVAPIPE_ICD
            NAMES lvp_icd.x86_64.json lvp_icd.json
            PATHS /usr/share/vulkan/icd.d /etc/vulkan/icd.d)
        if (TESSERA_LAYOUT_ANIMATION_LAVAPIPE_ICD)
            add_test(NAME layout_animation_golden COMMAND layout_animation_golden_tests)
            set_tests_properties(layout_animation_golden PROPERTIES
                ENVIRONMENT "VK_ICD_FILENAMES=${TESSERA_LAYOUT_ANIMATION_LAVAPIPE_ICD}"
                SKIP_REGULAR_EXPRESSION "skipped")
        endif()
    endif()

    # Interpolate-size lavapipe golden (issue #1313): a height transition to `auto` on a
    # `layout-animation: size` node resolves the keyword to the measured content height and grows
    # over five 50 ms ticks. Lavapipe lane only.
    add_executable(interpolate_size_golden_tests
        interpolate_size_golden_tests.cpp)
    target_compile_definitions(interpolate_size_golden_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf"
        TESSERA_INTERPOLATE_SIZE_GOLDEN_PATH="${PROJECT_SOURCE_DIR}/tests/golden/gpu/interpolate_size.png")
    target_link_libraries(interpolate_size_golden_tests PRIVATE
        tessera_app_window tessera_golden tessera_stb)
    if (UNIX)
        find_file(TESSERA_INTERPOLATE_SIZE_LAVAPIPE_ICD
            NAMES lvp_icd.x86_64.json lvp_icd.json
            PATHS /usr/share/vulkan/icd.d /etc/vulkan/icd.d)
        if (TESSERA_INTERPOLATE_SIZE_LAVAPIPE_ICD)
            add_test(NAME interpolate_size_golden COMMAND interpolate_size_golden_tests)
            set_tests_properties(interpolate_size_golden PROPERTIES
                ENVIRONMENT "VK_ICD_FILENAMES=${TESSERA_INTERPOLATE_SIZE_LAVAPIPE_ICD}"
                SKIP_REGULAR_EXPRESSION "skipped")
        endif()
    endif()

    # Weight-selected faces (issue #973): a 700 label paints with the extra bold face.
    add_executable(app_window_font_weight_tests
        app_window_font_weight_tests.cpp)
    target_compile_definitions(app_window_font_weight_tests PRIVATE
        TESSERA_PLEX_REGULAR="${PROJECT_SOURCE_DIR}/packages/tessera-fonts/ibm-plex/fonts/IBMPlexSans-Regular.ttf"
        TESSERA_PLEX_BOLD="${PROJECT_SOURCE_DIR}/packages/tessera-fonts/ibm-plex/fonts/IBMPlexSans-Bold.ttf")
    target_link_libraries(app_window_font_weight_tests PRIVATE tessera_app_window)
    add_test(NAME app_window_font_weight COMMAND app_window_font_weight_tests)
    set_tests_properties(app_window_font_weight PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")

    # A filtered card (issue #617) presented through a real swapchain: the direct path reopens the
    # swapchain image with a Load pass for its layer passes. Prints `skipped` without a presentation
    # surface, which the property below turns into a skip.
    add_executable(app_window_filter_tests
        app_window_filter_tests.cpp)
    target_compile_definitions(app_window_filter_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_filter_tests PRIVATE tessera_app_window)
    add_test(NAME app_window_filter COMMAND app_window_filter_tests)
    set_tests_properties(app_window_filter PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # Lavapipe golden of CSS `font-family` selection (V-01): lavapipe lane only.
    add_executable(font_family_golden_tests
        font_family_golden_tests.cpp)
    target_compile_definitions(font_family_golden_tests PRIVATE
        TESSERA_PLEX_REGULAR="${PROJECT_SOURCE_DIR}/packages/tessera-fonts/ibm-plex/fonts/IBMPlexSans-Regular.ttf"
        TESSERA_PLEX_BOLD="${PROJECT_SOURCE_DIR}/packages/tessera-fonts/ibm-plex/fonts/IBMPlexSans-Bold.ttf"
        TESSERA_PLEX_MONO="${PROJECT_SOURCE_DIR}/packages/tessera-fonts/ibm-plex/fonts/IBMPlexMono-Bold.ttf"
        TESSERA_PHUDU="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/Phudu-ExtraBold.ttf"
        TESSERA_FONT_FAMILY_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/gpu/font_family")
    target_link_libraries(font_family_golden_tests PRIVATE tessera_app_window tessera_golden tessera_stb)
    if (UNIX)
        find_file(TESSERA_FONT_FAMILY_LAVAPIPE_ICD
            NAMES lvp_icd.x86_64.json lvp_icd.json
            PATHS /usr/share/vulkan/icd.d /etc/vulkan/icd.d)
        if (TESSERA_FONT_FAMILY_LAVAPIPE_ICD)
            add_test(NAME font_family_golden COMMAND font_family_golden_tests)
            set_tests_properties(font_family_golden PROPERTIES
                ENVIRONMENT "VK_ICD_FILENAMES=${TESSERA_FONT_FAMILY_LAVAPIPE_ICD}"
                SKIP_REGULAR_EXPRESSION "skipped")
        endif()
    endif()

    # Lavapipe golden of the overlay scrollbar and the overscroll stretch (#1405). The ctest entry is
    # registered on the lavapipe lane only; the test skips without a Vulkan device and writes only
    # with --update-goldens on the reference host.
    add_executable(scrollbar_golden_tests
        scrollbar_golden_tests.cpp)
    target_compile_definitions(scrollbar_golden_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf"
        TESSERA_SCROLLBAR_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/gpu/scrollbar")
    target_link_libraries(scrollbar_golden_tests PRIVATE tessera_app_window tessera_golden tessera_stb)
    if (UNIX)
        find_file(TESSERA_SCROLLBAR_LAVAPIPE_ICD
            NAMES lvp_icd.x86_64.json lvp_icd.json
            PATHS /usr/share/vulkan/icd.d /etc/vulkan/icd.d)
        if (TESSERA_SCROLLBAR_LAVAPIPE_ICD)
            add_test(NAME scrollbar_golden COMMAND scrollbar_golden_tests)
            set_tests_properties(scrollbar_golden PROPERTIES
                ENVIRONMENT "VK_ICD_FILENAMES=${TESSERA_SCROLLBAR_LAVAPIPE_ICD}"
                SKIP_REGULAR_EXPRESSION "skipped")
        endif()
    endif()

    # Style-engine remainder golden (issues #1305, #1307, #1308, #1311): lavapipe lane only.
    add_executable(style_remainder_golden_tests
        style_remainder_golden_tests.cpp)
    target_compile_definitions(style_remainder_golden_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf"
        TESSERA_STYLE_REMAINDER_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/gpu/style_remainder")
    target_link_libraries(style_remainder_golden_tests PRIVATE tessera_app_window tessera_golden tessera_stb)
    if (UNIX)
        find_file(TESSERA_STYLE_REMAINDER_LAVAPIPE_ICD
            NAMES lvp_icd.x86_64.json lvp_icd.json
            PATHS /usr/share/vulkan/icd.d /etc/vulkan/icd.d)
        if (TESSERA_STYLE_REMAINDER_LAVAPIPE_ICD)
            add_test(NAME style_remainder_golden COMMAND style_remainder_golden_tests)
            set_tests_properties(style_remainder_golden PROPERTIES
                ENVIRONMENT "VK_ICD_FILENAMES=${TESSERA_STYLE_REMAINDER_LAVAPIPE_ICD}"
                SKIP_REGULAR_EXPRESSION "skipped")
        endif()
    endif()

    # TreeChart scene golden (docs/design/chart-companion-types.md section 3): lavapipe lane only.
    add_executable(tree_chart_golden_tests
        tree_chart_golden_tests.cpp)
    target_compile_definitions(tree_chart_golden_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf"
        TESSERA_TREE_CHART_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/gpu/tree_chart")
    target_link_libraries(tree_chart_golden_tests PRIVATE
        tessera_app_window tessera_chart_tree tessera_golden tessera_stb)
    if (UNIX)
        find_file(TESSERA_TREE_CHART_LAVAPIPE_ICD
            NAMES lvp_icd.x86_64.json lvp_icd.json
            PATHS /usr/share/vulkan/icd.d /etc/vulkan/icd.d)
        if (TESSERA_TREE_CHART_LAVAPIPE_ICD)
            add_test(NAME tree_chart_golden COMMAND tree_chart_golden_tests)
            set_tests_properties(tree_chart_golden PROPERTIES
                ENVIRONMENT "VK_ICD_FILENAMES=${TESSERA_TREE_CHART_LAVAPIPE_ICD}"
                SKIP_REGULAR_EXPRESSION "skipped")
        endif()
    endif()

    add_executable(app_window_smoke_tests
        app_window_smoke_tests.cpp)
    target_compile_definitions(app_window_smoke_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_smoke_tests PRIVATE tessera_app_window)
    add_test(NAME app_window_smoke COMMAND app_window_smoke_tests)
    set_tests_properties(app_window_smoke PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")

    # The P1 chrome sequence (ADR-044): custom title bar mounted before the first frame, or degraded.
    add_executable(app_window_chrome_tests
        app_window_chrome_tests.cpp)
    target_compile_definitions(app_window_chrome_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_chrome_tests PRIVATE tessera_app_window)
    add_test(NAME app_window_chrome COMMAND app_window_chrome_tests)
    set_tests_properties(app_window_chrome PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")

    # A resized window repaints in full on the recreated swapchain and idles once settled.
    add_executable(app_window_resize_tests
        app_window_resize_tests.cpp)
    target_compile_definitions(app_window_resize_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_resize_tests PRIVATE tessera_app_window)
    add_test(NAME app_window_resize COMMAND app_window_resize_tests)
    set_tests_properties(app_window_resize PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped"
        TIMEOUT 60)

    # The re-resolvable sheet forms (issue #1251): a PreparedStyleSheet resolves @media against the
    # window/capture rectangle and re-resolves on a breakpoint crossing; a CompiledStyleSheet keeps
    # its frozen answer.
    add_executable(app_window_prepared_sheet_tests
        app_window_prepared_sheet_tests.cpp)
    target_compile_definitions(app_window_prepared_sheet_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_prepared_sheet_tests PRIVATE tessera_app_window)
    add_test(NAME app_window_prepared_sheet COMMAND app_window_prepared_sheet_tests)
    set_tests_properties(app_window_prepared_sheet PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped"
        TIMEOUT 120)

    # Multi-window (issue #228, docs/design/multi-window.md): two windows present through one shared
    # `WindowDevice`, closing one leaves the other running, and a resize of one does not relayout the
    # other. It runs on whatever device the lane has; a lane with no presentation surface prints
    # `skipped`, which the property below turns into a skip rather than a pass.
    # The offscreen pool on a real window (offscreen-layers.md section 5e): six masked boxes need two
    # live targets, and a pool too small for them is a counter, run stats and one warning.
    add_executable(app_window_offscreen_tests
        app_window_offscreen_tests.cpp)
    target_compile_definitions(app_window_offscreen_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_offscreen_tests PRIVATE tessera_app_window tessera_diagnostics)
    add_test(NAME app_window_offscreen COMMAND app_window_offscreen_tests)
    set_tests_properties(app_window_offscreen PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")

    # The diagnostics overlay panel (issue #1024) recorded after the scene on a real window.
    add_executable(app_window_overlay_tests
        app_window_overlay_tests.cpp)
    target_compile_definitions(app_window_overlay_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_overlay_tests PRIVATE tessera_app_window)
    add_test(NAME app_window_overlay COMMAND app_window_overlay_tests)
    set_tests_properties(app_window_overlay PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")

    # Issue #1611 (ADR-104 follow-up 3): a device group provides the TimerHost that `useNow` and timer
    # effects require, anchored once, and idles while no timer is armed. Null backend, no surface.
    add_executable(app_window_services_tests app_window_services_tests.cpp)
    target_link_libraries(app_window_services_tests PRIVATE tessera_app_window)
    add_test(NAME app_window_services COMMAND app_window_services_tests)
    set_tests_properties(app_window_services PROPERTIES SKIP_REGULAR_EXPRESSION "skipped")

    # Issue #1859: the UI-thread watchdog threshold on WindowOptions/WindowDeviceOptions reaches the
    # group watchdog, a direct group pump counts as exactly one UI tick, abandoned shutdowns are
    # counted in the group's metrics and in-memory faces read no font file. Null backend, no surface.
    add_executable(app_window_watchdog_tests app_window_watchdog_tests.cpp)
    target_compile_definitions(app_window_watchdog_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_watchdog_tests PRIVATE
        tessera_app_window tessera_app tessera_runtime tessera_diagnostics)
    add_test(NAME app_window_watchdog COMMAND app_window_watchdog_tests)
    set_tests_properties(app_window_watchdog PROPERTIES SKIP_REGULAR_EXPRESSION "skipped")

    # Issue #1859: faces named by a path load off the UI thread; the window holds its first frame,
    # keeps handling input and timers, reports a failed load and closes during one.
    add_executable(app_window_font_load_tests app_window_font_load_tests.cpp)
    target_compile_definitions(app_window_font_load_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_font_load_tests PRIVATE
        tessera_app_window tessera_appfw_core tessera_runtime)
    add_test(NAME app_window_font_load COMMAND app_window_font_load_tests)
    set_tests_properties(app_window_font_load PROPERTIES SKIP_REGULAR_EXPRESSION "skipped")

    # appfw-vs-gpui section 9 item 4: a held ActivityGuard shortens the group park to the activity
    # poll (WindowDevice::next_wait_seconds), and releasing it restores the idle clamp. Null backend.
    add_executable(app_window_activity_tests app_window_activity_tests.cpp)
    target_link_libraries(app_window_activity_tests PRIVATE tessera_app_window)
    add_test(NAME app_window_activity COMMAND app_window_activity_tests)
    set_tests_properties(app_window_activity PROPERTIES SKIP_REGULAR_EXPRESSION "skipped")

    add_executable(app_window_multi_tests
        app_window_multi_tests.cpp)
    target_compile_definitions(app_window_multi_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_multi_tests PRIVATE tessera_app_window)
    add_test(NAME app_window_multi COMMAND app_window_multi_tests)
    set_tests_properties(app_window_multi PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")

    # Issue #180: two windows driven by ONE loop. `WindowDevice::pump_windows_once()` gives every
    # registered window one bounded iteration, so the acceptance's "independent lifecycle, damage and
    # pacing" is asserted on the real GPU: both windows present in the same group tick, a change in
    # one paints only that one, and a settled window presents nothing. A lane with no presentation
    # surface prints `skipped`, which the property below turns into a skip rather than a pass.
    add_executable(app_window_multi_loop_tests
        app_window_multi_loop_tests.cpp)
    target_compile_definitions(app_window_multi_loop_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_multi_loop_tests PRIVATE tessera_app_window)
    add_test(NAME app_window_multi_loop COMMAND app_window_multi_loop_tests)
    set_tests_properties(app_window_multi_loop PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")

    # Issue #1852: an app-owned event loop drives Tessera instead of run(). `run_once`/`pump` is
    # one bounded iteration, `next_wait_seconds` is the deadline the host loop sleeps for, and
    # `wake_handle` is the OS handle its wait set adds. The acceptance is asserted on a real
    # presenting window (a settled host presents nothing, a due timer and a posted completion run
    # on the next iteration, and the behavior deadline is exact under the injected ManualClock);
    # a lane with no presentation surface prints `skipped`, turned into a skip below.
    add_executable(app_window_pump_tests
        app_window_pump_tests.cpp)
    target_compile_definitions(app_window_pump_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_pump_tests PRIVATE tessera_app_window)
    add_test(NAME app_window_pump COMMAND app_window_pump_tests)
    set_tests_properties(app_window_pump PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")

    # Issue #181: a tray app runs with no visible window and zero presents, and shows a window on
    # activation. The acceptance is asserted on the real GPU because "zero presents" is a claim about
    # the present path: a lane with no presentation surface prints `skipped`, which the property
    # below turns into a skip rather than a pass.
    add_executable(app_window_tray_tests
        app_window_tray_tests.cpp)
    target_compile_definitions(app_window_tray_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_tray_tests PRIVATE tessera_app_window)
    add_test(NAME app_window_tray COMMAND app_window_tray_tests)
    set_tests_properties(app_window_tray PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")

    # The window-driver layout-animation seams (element-transitions-v1 section 3.7, issue #1809):
    # hidden-window and view-transition-update snap wiring plus the low-power signal on WindowHost.
    # Skips without a presentation surface.
    add_executable(app_window_layout_motion_tests
        app_window_layout_motion_tests.cpp)
    target_compile_definitions(app_window_layout_motion_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_layout_motion_tests PRIVATE tessera_app_window)
    add_test(NAME app_window_layout_motion COMMAND app_window_layout_motion_tests)
    set_tests_properties(app_window_layout_motion PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")

    # Multi-frame sync: two frames in flight paced by one timeline semaphore on the swapchain path,
    # driven through the single-iteration seam, with the backend's validation counter proving the
    # run (including teardown) is validation-clean.
    add_executable(vulkan_timeline_frame_tests
        vulkan_timeline_frame_tests.cpp)
    target_compile_definitions(vulkan_timeline_frame_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(vulkan_timeline_frame_tests PRIVATE tessera_app_window)
    add_test(NAME vulkan_timeline_frames COMMAND vulkan_timeline_frame_tests)
    set_tests_properties(vulkan_timeline_frames PROPERTIES
        # ": skipped" only: the success line reports a slot_skips counter, which a bare "skipped"
        # pattern would misread as a skipped test.
        SKIP_REGULAR_EXPRESSION ": skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # The presented frame culls the paint pass to the window (issue #1142): a 400-row list paints the
    # visible rows only, and `runtime.cullDraws=false` paints every node.
    add_executable(app_window_cull_tests
        app_window_cull_tests.cpp)
    target_compile_definitions(app_window_cull_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_cull_tests PRIVATE tessera_app_window)
    add_test(NAME app_window_cull COMMAND app_window_cull_tests)
    set_tests_properties(app_window_cull PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")

    # Occluded/minimized pause: the single-iteration seam (WindowHost::pump_once) with metrics
    # snapshots that report the lifecycle, so the pause, the input-draining park and the full
    # repaint on resume are deterministic and need no real OS focus/occlusion change.
    add_executable(app_window_occluded_tests
        app_window_occluded_tests.cpp)
    target_compile_definitions(app_window_occluded_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_occluded_tests PRIVATE tessera_app_window)
    add_test(NAME app_window_occluded COMMAND app_window_occluded_tests)
    set_tests_properties(app_window_occluded PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")

    # Runtime-config pause wiring: the same hidden-window pump_once seam driven twice, first with
    # the default `pauseWhenOccluded=true` (nothing presents while occluded) and then with
    # `WindowOptions::runtime.pauseWhenOccluded=false` (the occluded/minimized window keeps
    # presenting). The disabled-policy arm is also covered at the unit level without a GPU.
    add_executable(app_window_occluded_config_tests
        app_window_occluded_config_tests.cpp)
    target_compile_definitions(app_window_occluded_config_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_occluded_config_tests PRIVATE tessera_app_window)
    add_test(NAME app_window_occluded_config COMMAND app_window_occluded_config_tests)
    set_tests_properties(app_window_occluded_config PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")

    # Host-owned caret blink: a ManualClock injected through WindowOptions::clock drives the blink
    # on a real hidden window through the single-iteration seam. One frame per visibility flip, no
    # frames while the caret is inactive or the window is paused.
    add_executable(app_window_caret_tests
        app_window_caret_tests.cpp)
    target_compile_definitions(app_window_caret_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_caret_tests PRIVATE tessera_app_window)
    add_test(NAME caret_blink_host COMMAND app_window_caret_tests)
    set_tests_properties(caret_blink_host PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")

    # The blink reaching the paint payload (text-editing-v1 section 12): `WindowOptions::caret_active`
    # is the app's focus policy and `WindowOptions::caret_target` is where the driver pushes the blink
    # result. Without both the host's state machine runs but nothing it decides reaches
    # `TextDecoration`, so paint draws a solid caret forever.
    add_executable(app_window_caret_target_tests
        app_window_caret_target_tests.cpp)
    target_compile_definitions(app_window_caret_target_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_caret_target_tests PRIVATE tessera_app_window)
    add_test(NAME caret_blink_target COMMAND app_window_caret_target_tests)
    set_tests_properties(caret_blink_target PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")

    # The generated-component caret seam (issue #1273): the app installs only `app::CaretSeam`, and
    # the driver finds the focused field by walking the tree (the runtime registers on its node).
    # Focus moves between two fields and the blink follows, then blurring idles the window.
    add_executable(app_window_caret_seam_tests
        app_window_caret_seam_tests.cpp)
    target_compile_definitions(app_window_caret_seam_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_caret_seam_tests PRIVATE tessera_app_window)
    add_test(NAME caret_blink_seam COMMAND app_window_caret_seam_tests)
    set_tests_properties(caret_blink_seam PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")

    # The caret with no options at all (issue #1238): the host follows the router's focused field.
    add_executable(app_window_caret_default_tests
        app_window_caret_default_tests.cpp)
    target_compile_definitions(app_window_caret_default_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_caret_default_tests PRIVATE tessera_app_window)
    add_test(NAME caret_blink_default COMMAND app_window_caret_default_tests)
    set_tests_properties(caret_blink_default PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")

    # The adaptive render-scale consumer (docs/design/performance.md 6.1): a real hidden window and
    # swapchain prove that scale 1.0 keeps the direct full-size path, a forced downgrade renders into
    # the smaller target and presents through the resample without recreating the swapchain, and the
    # recovery returns the target extent - all validation-clean.
    add_executable(app_window_render_scale_tests
        app_window_render_scale_tests.cpp)
    target_compile_definitions(app_window_render_scale_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_render_scale_tests PRIVATE
        tessera_app_window
        tessera_scale)
    add_test(NAME app_window_render_scale COMMAND app_window_render_scale_tests)

    # The ADR-083 persistent frame target on the real window path: full-quality frames paint into
    # the window's target and are copied into the swapchain image; the scaled path is unchanged.
    # Validation-clean with synchronization validation. Skips without a presentation surface.
    add_executable(app_window_frame_target_tests
        app_window_frame_target_tests.cpp)
    target_compile_definitions(app_window_frame_target_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_frame_target_tests PRIVATE tessera_app_window)
    add_test(NAME app_window_frame_target COMMAND app_window_frame_target_tests)

    # The view-transition compositor on the real window path (issue #1810): circle-reveal SDF
    # frames, zero presents after Finished, budget/hidden/capture skips. Skips without a
    # presentation surface.
    add_executable(app_window_view_transition_tests
        app_window_view_transition_tests.cpp)
    target_compile_definitions(app_window_view_transition_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_view_transition_tests PRIVATE tessera_app_window tessera_diagnostics tessera_runtime)
    add_test(NAME app_window_view_transition COMMAND app_window_view_transition_tests)
    set_tests_properties(app_window_view_transition PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")

    # What the transition frames cost: no UI paint under a covering composite, and the renderer's
    # ring back at its normal length afterwards.
    add_executable(app_window_transition_cost_tests
        app_window_transition_cost_tests.cpp)
    target_compile_definitions(app_window_transition_cost_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_transition_cost_tests PRIVATE tessera_app_window tessera_runtime)
    add_test(NAME app_window_transition_cost COMMAND app_window_transition_cost_tests)
    set_tests_properties(app_window_transition_cost PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")

    # The app-facing underlay/overlay hooks on the real window path (ADR-146 landing 4, issue
    # #1850): a red underlay clear and a white overlay quad around the UI prove the
    # underlay -> UI -> overlay readback order, a non-requesting hook presents nothing, and
    # unregistering restores the plain frame byte-for-byte. Skips without a presentation surface or
    # the validation layer.
    add_executable(app_window_frame_layers_tests
        app_window_frame_layers_tests.cpp)
    target_compile_definitions(app_window_frame_layers_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_frame_layers_tests PRIVATE tessera_app_window)
    add_test(NAME app_window_frame_layers COMMAND app_window_frame_layers_tests)
    set_tests_properties(app_window_frame_layers PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")

    # The frame-layers sample's lavapipe golden (ADR-146 landing 4, issue #1850): the animated
    # underlay, the opaque/translucent UI and the overlay marker composited in order. The sample
    # renders it through a hidden WindowHost and compares with tests/golden/gpu/frame_layers.png
    # under the repository's 1 LSB + 0.1% budget. Registered only when the sample is built (it is
    # gated by TESSERA_BUILD_POC + Vulkan); a host without a presentation surface or lavapipe prints
    # a skip line and exits 0.
    if (TARGET frame_layers)
        add_test(NAME frame_layers_golden COMMAND frame_layers --golden)
        set_tests_properties(frame_layers_golden PROPERTIES
            SKIP_REGULAR_EXPRESSION "skipped")
        if (UNIX)
            find_file(TESSERA_FRAME_LAYERS_LAVAPIPE_ICD
                NAMES lvp_icd.x86_64.json lvp_icd.json
                PATHS /usr/share/vulkan/icd.d /etc/vulkan/icd.d)
            if (TESSERA_FRAME_LAYERS_LAVAPIPE_ICD)
                set_tests_properties(frame_layers_golden PROPERTIES
                    ENVIRONMENT "VK_ICD_FILENAMES=${TESSERA_FRAME_LAYERS_LAVAPIPE_ICD}")
            endif()
        endif()
    endif()

    # ADR-083 measurement gate on the window path (follow-up 8): GPU and CPU frame time per scene and
    # frameTarget mode. A tool, not a test.
    add_executable(app_window_frame_target_measure
        app_window_frame_target_measure.cpp)
    target_compile_definitions(app_window_frame_target_measure PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_frame_target_measure PRIVATE tessera_app_window)

    # Lavapipe golden for the SVG element contact sheet (#1159): the TSX sheet compiled through the
    # svg rewrite/codegen emit tool, painted through the vector stack into an offscreen capture and
    # compared with tests/golden/gpu/svg_elements.png at tolerance 0. Registered on the lavapipe
    # lane only; the test skips on a hardware device or without ThorVG.
    if (TARGET codegen_svg_tsx_headers)
        add_executable(svg_elements_golden_tests
            svg_elements_golden_tests.cpp)
        target_compile_definitions(svg_elements_golden_tests PRIVATE
            TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf"
            TESSERA_SVG_ELEMENTS_GOLDEN_PATH="${PROJECT_SOURCE_DIR}/tests/golden/gpu/svg_elements.png")
        target_include_directories(svg_elements_golden_tests PRIVATE
            ${PROJECT_BINARY_DIR}/src/compiler/codegen/codegen_svg_tsx
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures)
        add_dependencies(svg_elements_golden_tests codegen_svg_tsx_headers)
        target_link_libraries(svg_elements_golden_tests PRIVATE
            tessera_app_window tessera_golden tessera_stb tessera_rhi_vulkan)
        if (UNIX)
            find_file(TESSERA_SVG_ELEMENTS_LAVAPIPE_ICD
                NAMES lvp_icd.x86_64.json lvp_icd.json
                PATHS /usr/share/vulkan/icd.d /etc/vulkan/icd.d)
            if (TESSERA_SVG_ELEMENTS_LAVAPIPE_ICD)
                add_test(NAME svg_elements_golden COMMAND svg_elements_golden_tests)
                set_tests_properties(svg_elements_golden PROPERTIES
                    ENVIRONMENT "VK_ICD_FILENAMES=${TESSERA_SVG_ELEMENTS_LAVAPIPE_ICD}"
                    SKIP_REGULAR_EXPRESSION "skipped")
            endif()
        endif()
    endif()

    # Lavapipe golden of the `Video`/`AudioPlayer` chrome (#1301): the generated MediaProbe fixture
    # with media.css and the generated icons. Lavapipe lane only, like the sheet above.
    if (TARGET codegen_media_tsx_headers)
        add_executable(media_chrome_golden_tests media_chrome_golden_tests.cpp)
        target_compile_definitions(media_chrome_golden_tests PRIVATE
            TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf"
            TESSERA_MEDIA_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/media.css"
            TESSERA_MEDIA_CHROME_GOLDEN_PATH="${PROJECT_SOURCE_DIR}/tests/golden/gpu/media_chrome.png")
        target_include_directories(media_chrome_golden_tests PRIVATE
            ${PROJECT_BINARY_DIR}/src/compiler/codegen/codegen_media_tsx
            ${PROJECT_SOURCE_DIR}/tests/unit
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures)
        add_dependencies(media_chrome_golden_tests codegen_media_tsx_headers)
        target_link_libraries(media_chrome_golden_tests PRIVATE
            tessera_app_window tessera_golden tessera_stb tessera_rhi_vulkan
            tessera_media_view tessera_hal_audio tessera_rhi_null)
        if (UNIX)
            find_file(TESSERA_MEDIA_CHROME_LAVAPIPE_ICD
                NAMES lvp_icd.x86_64.json lvp_icd.json
                PATHS /usr/share/vulkan/icd.d /etc/vulkan/icd.d)
            if (TESSERA_MEDIA_CHROME_LAVAPIPE_ICD)
                add_test(NAME media_chrome_golden COMMAND media_chrome_golden_tests)
                set_tests_properties(media_chrome_golden PROPERTIES
                    ENVIRONMENT "VK_ICD_FILENAMES=${TESSERA_MEDIA_CHROME_LAVAPIPE_ICD}"
                    SKIP_REGULAR_EXPRESSION "skipped")
            endif()
        endif()
    endif()

    # Lavapipe contact sheets for CSS animation of SVG presentation properties (#1322): a line-draw
    # (`stroke-dashoffset`) and an equal-command `d` morph, each at five fixed instants through the
    # real capture path. Registered on the lavapipe lane only; the test skips on a hardware device
    # or without ThorVG.
    add_executable(svg_animation_golden_tests
        svg_animation_golden_tests.cpp)
    target_compile_definitions(svg_animation_golden_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf"
        TESSERA_SVG_ANIMATION_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/gpu")
    target_link_libraries(svg_animation_golden_tests PRIVATE
        tessera_app_window tessera_golden tessera_stb tessera_rhi_vulkan)
    if (UNIX)
        find_file(TESSERA_SVG_ANIMATION_LAVAPIPE_ICD
            NAMES lvp_icd.x86_64.json lvp_icd.json
            PATHS /usr/share/vulkan/icd.d /etc/vulkan/icd.d)
        if (TESSERA_SVG_ANIMATION_LAVAPIPE_ICD)
            add_test(NAME svg_animation_golden COMMAND svg_animation_golden_tests)
            set_tests_properties(svg_animation_golden PROPERTIES
                ENVIRONMENT "VK_ICD_FILENAMES=${TESSERA_SVG_ANIMATION_LAVAPIPE_ICD}"
                SKIP_REGULAR_EXPRESSION "skipped")
        endif()
    endif()

    # The SVG stack on the real window path (ADR-071): an asset bundle given through WindowOptions is
    # painted by a scene node, every frame a new raster that routes to the GPU rasterizer, flushed
    # ahead of the draw list - validation-clean with two frames in flight.
    add_executable(app_window_vector_tests
        app_window_vector_tests.cpp)
    target_compile_definitions(app_window_vector_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_vector_tests PRIVATE
        tessera_app_window
        tessera_path)
    add_test(NAME app_window_vector COMMAND app_window_vector_tests)

    # A frame that draws more vector textures than the cache budget.
    add_executable(app_window_vector_memory_tests
        app_window_vector_memory_tests.cpp)
    target_compile_definitions(app_window_vector_memory_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_vector_memory_tests PRIVATE
        tessera_app_window
        tessera_path)
    add_test(NAME app_window_vector_memory COMMAND app_window_vector_memory_tests)

    # Behaviors on the capture path (gap V-26): a CLI-generated page with `useElementSize` and an
    # `onScroll` route. Host-only, like every fixture the target-built code generator produces.
    if (NOT CMAKE_CROSSCOMPILING AND TARGET tessera_codegen_cli)
        set(_capture_fixture ${PROJECT_SOURCE_DIR}/tests/fixtures/capture/ScrollRoute.tsx)
        set(_capture_gen ${CMAKE_CURRENT_BINARY_DIR}/capture_behaviors)
        add_custom_command(
            OUTPUT ${_capture_gen}/ScrollRoute.g.hpp
                   ${_capture_gen}/ScrollRoute.hpp
                   ${_capture_gen}/ScrollRoute.cpp
            COMMAND ${CMAKE_COMMAND} -E make_directory ${_capture_gen}
            COMMAND $<TARGET_FILE:tessera_codegen_cli> --write
                    --out ${_capture_gen} --namespace demo --salt demo ${_capture_fixture}
            DEPENDS tessera_codegen_cli ${_capture_fixture}
            COMMENT "Generating the capture behaviors fixture"
            VERBATIM)
        add_executable(app_capture_behaviors_tests
            capture_behaviors_tests.cpp
            ${_capture_gen}/ScrollRoute.cpp
            ${_capture_gen}/ScrollRoute.g.hpp)
        target_include_directories(app_capture_behaviors_tests PRIVATE ${_capture_gen})
        target_compile_definitions(app_capture_behaviors_tests PRIVATE
            TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
        target_link_libraries(app_capture_behaviors_tests PRIVATE
            tessera_app_window
            tessera_text_edit
            tessera_animation)
        add_test(NAME app_capture_behaviors COMMAND app_capture_behaviors_tests)
        set_tests_properties(app_capture_behaviors PROPERTIES
            SKIP_REGULAR_EXPRESSION "skipped")
    endif ()

    # The raster-image stack on the capture path (#1299): an Image payload with an embedded bundle
    # paints; a missing asset stays the documented no-op. Windowless, so it runs wherever capture
    # does and skips cleanly otherwise.
    add_executable(app_window_image_tests
        app_window_image_tests.cpp)
    target_compile_definitions(app_window_image_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf"
        TESSERA_CHECKER_PNG="${PROJECT_SOURCE_DIR}/tests/fixtures/assets/checker.png")
    target_link_libraries(app_window_image_tests PRIVATE
        tessera_app_window
        tessera_assets)
    add_test(NAME app_window_image COMMAND app_window_image_tests)

    # V-19: a window releases evicted image textures as its frames finish.
    add_executable(app_window_image_memory_tests
        app_window_image_memory_tests.cpp)
    target_compile_definitions(app_window_image_memory_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf"
        TESSERA_CHECKER_PNG="${PROJECT_SOURCE_DIR}/tests/fixtures/assets/checker.png")
    target_link_libraries(app_window_image_memory_tests PRIVATE
        tessera_app_window
        tessera_assets)
    add_test(NAME app_window_image_memory COMMAND app_window_image_memory_tests)
    set_tests_properties(app_window_image_memory PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    add_executable(app_window_memory_pressure_tests
        app_window_memory_pressure_tests.cpp)
    target_compile_definitions(app_window_memory_pressure_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf"
        TESSERA_CHECKER_PNG="${PROJECT_SOURCE_DIR}/tests/fixtures/assets/checker.png")
    target_link_libraries(app_window_memory_pressure_tests PRIVATE
        tessera_app_window
        tessera_assets)
    add_test(NAME app_window_memory_pressure COMMAND app_window_memory_pressure_tests)
    set_tests_properties(app_window_memory_pressure PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
    set_tests_properties(app_window_image PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
    set_tests_properties(app_window_vector app_window_vector_memory PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
    set_tests_properties(app_window_render_scale PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # The adaptive present cap on the real window path (docs/design/performance.md section 6, step
    # 3): a downgrade lowers the pacer's cap to the next refresh divisor, so the effective present
    # interval doubles at the next frame boundary and returns on upgrade - through the pacer's
    # existing rate-change path, with no swapchain recreation.
    add_executable(app_window_present_cap_tests
        app_window_present_cap_tests.cpp)
    target_compile_definitions(app_window_present_cap_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_present_cap_tests PRIVATE
        tessera_app_window)
    add_test(NAME app_window_present_cap COMMAND app_window_present_cap_tests)
    set_tests_properties(app_window_present_cap PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped"
        FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

    # Window-path input: real hidden window + swapchain, normalized events posted through
    # WindowHost::post_input, generated click/typing handlers. The generated demo is host-only.
    if (TARGET tessera_compiler_demo)
        add_executable(app_window_input_tests
            app_window_input_tests.cpp)
        target_compile_definitions(app_window_input_tests PRIVATE
            TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
        target_link_libraries(app_window_input_tests PRIVATE
            tessera_app_window
            tessera_compiler_demo)
        add_test(NAME app_window_input COMMAND app_window_input_tests)
        set_tests_properties(app_window_input PROPERTIES
            SKIP_REGULAR_EXPRESSION "skipped")

        # Windows Telex end to end (#1894): opt-in (TESSERA_TELEX_E2E=1), needs a desktop.
        if (WIN32)
            add_executable(app_window_ime_telex_tests
                app_window_ime_telex_tests.cpp)
            target_compile_definitions(app_window_ime_telex_tests PRIVATE
                TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
            target_link_libraries(app_window_ime_telex_tests PRIVATE
                tessera_app_window
                tessera_compiler_demo ole32 uuid)
            add_test(NAME app_window_ime_telex COMMAND app_window_ime_telex_tests)
            set_tests_properties(app_window_ime_telex PROPERTIES
                SKIP_REGULAR_EXPRESSION "skipped")
        endif()
    endif()

    # The app runtime: frame hooks and the completion queue on the window loop (#1238).
    add_executable(app_window_runtime_tests
        app_window_runtime_tests.cpp)
    target_compile_definitions(app_window_runtime_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_runtime_tests PRIVATE tessera_app_window)
    add_test(NAME app_window_runtime COMMAND app_window_runtime_tests)
    set_tests_properties(app_window_runtime PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")

    # The updater health report after the first presented frame (#1862).
    add_executable(app_window_health_tests
        app_window_health_tests.cpp)
    target_compile_definitions(app_window_health_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_health_tests PRIVATE
        tessera_app_window tessera_appfw_update_launch)
    add_test(NAME app_window_health COMMAND app_window_health_tests)
    set_tests_properties(app_window_health PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")

    # The frame-boundary hook of the window driver (#1225).
    add_executable(app_window_frame_hook_tests
        app_window_frame_hook_tests.cpp)
    target_compile_definitions(app_window_frame_hook_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
    target_link_libraries(app_window_frame_hook_tests PRIVATE tessera_app_window)
    add_test(NAME app_window_frame_hook COMMAND app_window_frame_hook_tests)
    set_tests_properties(app_window_frame_hook PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")

    # The behavior route on the window path (issue #1183): bind_behaviors over the generated
    # behavior_forward components (goldens owned by behavior_forward_tests).
    if (EXISTS ${PROJECT_SOURCE_DIR}/tests/golden/codegen/behavior_forward/Shell.g.hpp)
        add_executable(app_window_behavior_tests
            app_window_behavior_tests.cpp)
        target_include_directories(app_window_behavior_tests PRIVATE
            ${PROJECT_SOURCE_DIR}/tests/golden/codegen/behavior_forward
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures/behavior_forward)
        target_compile_definitions(app_window_behavior_tests PRIVATE
            TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
        target_link_libraries(app_window_behavior_tests PRIVATE
            tessera_app_window
            tessera_text_edit
            tessera_animation)
        add_test(NAME app_window_behavior COMMAND app_window_behavior_tests)
        set_tests_properties(app_window_behavior PROPERTIES
            SKIP_REGULAR_EXPRESSION "skipped")
    endif()

    # `<Lottie>` on the window path (#1323): zero presents when paused or finished, pixels when not.
    if (TESSERA_ENABLE_THORVG)
        add_executable(app_window_lottie_tests app_window_lottie_tests.cpp)
        target_compile_definitions(app_window_lottie_tests PRIVATE
            TESSERA_LOTTIE_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures/lottie"
            TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
        target_link_libraries(app_window_lottie_tests PRIVATE tessera_app_window tessera_lottie)
        add_test(NAME app_window_lottie COMMAND app_window_lottie_tests)
        set_tests_properties(app_window_lottie PROPERTIES SKIP_REGULAR_EXPRESSION "skipped")
    endif()

    # Device-loss recovery on the real window path: one injected device-lost fault, release of the
    # lost generation, recovery through the runtime controller, a recreated device + presentation
    # stack, and frames presented afterwards. Needs the backend fault-injection seam.
    if (TESSERA_VULKAN_TEST_HOOKS)
        add_executable(app_window_recovery_tests
            app_window_recovery_tests.cpp)
        target_include_directories(app_window_recovery_tests PRIVATE
            ${PROJECT_SOURCE_DIR}/src/rendering/backend/vulkan/src
            ${PROJECT_SOURCE_DIR}/third_party/volk
            ${PROJECT_SOURCE_DIR}/third_party/vma)
        target_compile_definitions(app_window_recovery_tests PRIVATE
            VK_NO_PROTOTYPES
            TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
        if (WIN32)
            target_compile_definitions(app_window_recovery_tests PRIVATE
                VK_USE_PLATFORM_WIN32_KHR)
        elseif (TESSERA_X11_FOUND)
            target_compile_definitions(app_window_recovery_tests PRIVATE
                VK_USE_PLATFORM_XLIB_KHR)
            target_link_libraries(app_window_recovery_tests PRIVATE X11::X11)
        endif()
        target_link_libraries(app_window_recovery_tests PRIVATE
            tessera_app_window
            tessera_rhi_vulkan)
        add_test(NAME app_window_recovery COMMAND app_window_recovery_tests)
        set_tests_properties(app_window_recovery PROPERTIES
            SKIP_REGULAR_EXPRESSION "skipped"
            FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")

        # A D3D11 producer's NV12 picture drawn by a window, before and after a device loss (#1302).
        if (WIN32)
            add_executable(window_video_tests
                external/window_video_tests.cpp)
            target_include_directories(window_video_tests PRIVATE
                ${PROJECT_SOURCE_DIR}/src/rendering/backend/vulkan/src
                ${PROJECT_SOURCE_DIR}/third_party/volk
                ${PROJECT_SOURCE_DIR}/third_party/vma)
            target_compile_definitions(window_video_tests PRIVATE
                VK_NO_PROTOTYPES
                VK_USE_PLATFORM_WIN32_KHR
                TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
            target_link_libraries(window_video_tests PRIVATE
                tessera_app_window
                tessera_rhi_vulkan
                tessera_d3d11_test_producer)
            add_test(NAME window_video COMMAND window_video_tests)
            set_tests_properties(window_video PROPERTIES
                SKIP_REGULAR_EXPRESSION "window_video: skipped"
                FAIL_REGULAR_EXPRESSION "\\[vulkan\\]")
        endif()
    endif()
endif()


# Harness golden/gpu-smoke frame capture: capability gating (no device) plus an offscreen render of
# the fixture scene and a comparison against itself. Skips where Vulkan or lavapipe is unavailable.
if (TARGET tessera_harness_capture)
    add_executable(harness_frame_capture_tests
        harness_frame_capture_tests.cpp)
    target_compile_definitions(harness_frame_capture_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf"
        TESSERA_HARNESS_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/baseline/harness")
    target_link_libraries(harness_frame_capture_tests PRIVATE tessera_harness_capture)
    add_test(NAME harness_frame_capture COMMAND harness_frame_capture_tests)
    set_tests_properties(harness_frame_capture PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")

    # A form-bound TextInput paints its value: the generated FormPage base, rendered offscreen.
    if (TARGET tessera_harness_capture AND EXISTS ${PROJECT_SOURCE_DIR}/tests/golden/codegen/FormPage.g.hpp)
        add_executable(form_field_text_tests
            form_field_text_tests.cpp)
        target_include_directories(form_field_text_tests PRIVATE
            ${PROJECT_SOURCE_DIR}/tests/golden/codegen
            ${PROJECT_SOURCE_DIR}/tests/unit/codegen_base/fixtures)
        target_compile_definitions(form_field_text_tests PRIVATE
            TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf")
        target_link_libraries(form_field_text_tests PRIVATE tessera_harness_capture tessera_forms
            tessera_runtime tessera_scene tessera_text_edit tessera_virtual tessera_style_stylesheet)
        add_test(NAME form_field_text COMMAND form_field_text_tests)
        set_tests_properties(form_field_text PROPERTIES SKIP_REGULAR_EXPRESSION "skipped")
    endif ()

    # WindowChrome lavapipe goldens (ADR-044, window-chrome-v1.md section 8.1): the framework title
    # bar in both schemes at rest, maximized, with a hot control, blurred and with the title blank.
    # Baselines under tests/golden/baseline/window_chrome/; skips without a lavapipe device.
    add_executable(window_chrome_golden_tests
        window_chrome_golden_tests.cpp)
    target_compile_definitions(window_chrome_golden_tests PRIVATE
        TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf"
        TESSERA_CHROME_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/baseline/window_chrome")
    target_link_libraries(window_chrome_golden_tests PRIVATE tessera_harness_capture tessera_app)
    add_test(NAME window_chrome_golden COMMAND window_chrome_golden_tests)
    set_tests_properties(window_chrome_golden PROPERTIES
        SKIP_REGULAR_EXPRESSION "skipped")

    # LiveCapsule lavapipe goldens (issue #968): states x cutouts x themes plus mid-morph frames.
    # Skips unless the loader selects only lavapipe; baselines under tests/golden/baseline/live_capsule/.
    if (TARGET tessera_capsule)
        add_executable(live_capsule_golden_tests
            live_capsule_golden_tests.cpp)
        target_compile_definitions(live_capsule_golden_tests PRIVATE
            TESSERA_TEST_FONT="${PROJECT_SOURCE_DIR}/tests/fixtures/fonts/NotoSans-Regular.ttf"
            TESSERA_CAPSULE_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/golden/baseline/live_capsule"
            TESSERA_CAPSULE_CSS="${PROJECT_SOURCE_DIR}/packages/tessera-ui/live-capsule.css"
            TESSERA_CAPSULE_THEME="${PROJECT_SOURCE_DIR}/packages/tessera-ui/themes/instrument.theme.json")
        target_link_libraries(live_capsule_golden_tests PRIVATE tessera_harness_capture
            tessera_capsule tessera_style_theme)
        add_test(NAME live_capsule_golden COMMAND live_capsule_golden_tests)
        set_tests_properties(live_capsule_golden PROPERTIES
            SKIP_REGULAR_EXPRESSION "skipped")
    endif()
endif()

# Frame graph above the RHI (ADR-146, issue #1854): declaration validation, culling, dependency
# ordering, cycle detection, queue resolution and the plan cache. Null backend, deterministic.
tessera_add_test_executable(frame_graph_compile_tests TEST frame_graph_compile
    SOURCES frame_graph/frame_graph_compile_tests.cpp
    LIBS tessera_frame_graph tessera_rhi_null)

# Frame graph ordering and cache (ADR-146, issue #1854): RAW/WAR/WAW/explicit edges, cycle
# detection, queue resolution and the CompileKey plan cache. Split from frame_graph_compile_tests.
tessera_add_test_executable(frame_graph_order_tests TEST frame_graph_order
    SOURCES frame_graph/frame_graph_order_tests.cpp
    LIBS tessera_frame_graph tessera_rhi_null)

# Frame graph execution: ordered pass recording on the null backend and the culled-pass skip.
tessera_add_test_executable(frame_graph_record_tests TEST frame_graph_record
    SOURCES frame_graph/frame_graph_record_tests.cpp
    LIBS tessera_frame_graph tessera_rhi_null)

# Frame graph resource planning (ADR-146, issue #1854): transition/barrier derivation, transient
# lifetimes, pooled slots and memory-aliasing groups on the null RHI types.
tessera_add_test_executable(frame_graph_resources_tests TEST frame_graph_resources
    SOURCES frame_graph/frame_graph_resources_tests.cpp
    LIBS tessera_frame_graph tessera_rhi_null)

# Frame graph execution (ADR-146, issue #1854): executor-managed render-pass grouping, batched
# transitions with resource bindings, and atomic binding/transition/scratch refusals.
tessera_add_test_executable(frame_graph_execute_tests TEST frame_graph_execute
    SOURCES frame_graph/frame_graph_execute_tests.cpp
    LIBS tessera_frame_graph tessera_rhi_null)

# Frame-graph diagnostics (ADR-146 landing 6, issue #1854): counter values for a known graph,
# plan-cache hit/miss, per-pass CPU timings, trace marker order and the zero/unavailable accounting.
tessera_add_test_executable(frame_graph_diagnostics_tests TEST frame_graph_diagnostics
    SOURCES frame_graph/frame_graph_diagnostics_tests.cpp
    LIBS tessera_frame_graph tessera_rhi_null tessera_diagnostics)

# Frame graph render-pass grouping rules (ADR-146, issue #1854): merge compatibility and every
# break reason at compile time.
tessera_add_test_executable(frame_graph_grouping_tests TEST frame_graph_grouping
    SOURCES frame_graph/frame_graph_grouping_tests.cpp
    LIBS tessera_frame_graph tessera_rhi_null)

# The window frame's underlay/overlay graph passes (ADR-146 landing 4, issue #1850) on the null
# backend: pass order, declared target states, derived transitions, recording order, and the
# cleared-hook byte-for-byte return to the plain configuration. Runs everywhere.
tessera_add_test_executable(app_window_frame_layers_null_tests TEST app_window_frame_layers_null
    SOURCES app_window_frame_layers_null_tests.cpp
    INCLUDES ${PROJECT_SOURCE_DIR}/src/app
    LIBS tessera_frame_layers tessera_frame_graph tessera_rhi_null)
