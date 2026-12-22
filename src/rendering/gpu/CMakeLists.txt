# SPDX-License-Identifier: MIT

add_library(tessera_gpu STATIC
    batched2d_renderer.cpp
    batched2d_flush.cpp
    batched2d_clip.cpp
    batched2d_shadow.cpp
    # The exact-nearest textured quad (issue #682): integer texel math in the shader, no sampler.
    batched2d_texture_exact.cpp
    # External textures (RHI 1.37, issue #1302): imported BGRA and NV12 video quads.
    batched2d_external.cpp
    # The 4x presentation seam (S8): a sampled-quad pass that presents a multisampled frame through
    # its resolved image. Split out so the renderer core stays inside its size budget.
    batched2d_present.cpp
    batched2d_lcd.cpp
    # The texture-array half (RHI 1.7, issue #480 part 2): the frame's slot list and the array bind.
    # Split out so the renderer core stays inside its size budget.
    batched2d_texture_array.cpp
    batched2d_cull.cpp
    # The per-fragment gradient quad (ADR-076) and its record table.
    batched2d_gradient.cpp
    gradient_table.cpp
    batched2d_layer.cpp
    batched2d_layer_mask.cpp
    batched2d_mask_part.cpp
    batched2d_layer_filter.cpp
    batched2d_layer_retain.cpp
    batched2d_seam.cpp
    clip_state_table.cpp
    clip_buffer.cpp
    glass_blur.cpp
    glass_compositor.cpp
    glass_filter.cpp
    layer_retention.cpp
    offscreen_target_pool.cpp
    surface_renderer.cpp
    # View-transition capture and compose (issue #1810): A/B images and the effect composite.
    view_transition_images.cpp
    view_transition_compose.cpp
    shared_element_compose.cpp
    vertex_arena.cpp)

target_include_directories(tessera_gpu PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

# `SurfaceRenderer` composites into a `hal::NativeSurface` (ADR-050 section 7, AF6), so this library
# links the HAL's surface seam. That is an upward edge from the rendering layer to the HAL, which
# already exists (`src/app` links both) and is the intended one: the HAL boundary is *below*
# rendering, and the surface type is the only thing rendering borrows from it.
target_link_libraries(tessera_gpu PUBLIC tessera_rhi tessera_damage tessera_hal_surface)

target_compile_features(tessera_gpu PUBLIC cxx_std_23)

# Glass blur kernel/limits (issue #244): normalization, linear-sampling tap count, radius clamp,
# half-resolution decision and the 3 sigma dependency region. Registered here, not in the shared
# tests/unit registry, so this lane never edits a file another lane is working in.
if (TESSERA_BUILD_TESTS)
    enable_testing()

    add_executable(glass_blur_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/glass_blur_tests.cpp)
    target_link_libraries(glass_blur_tests PRIVATE tessera_gpu)
    add_test(NAME glass_blur COMMAND glass_blur_tests)

    # The three state clusters extracted from Batched2DRenderer (god-type audit slice 8):
    # ClipStateTable, VertexArena and GlassCompositor, tested directly rather than through a command
    # stream. Registered here for the same reason as glass_blur above.
    add_executable(gpu_collaborators_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/gpu_collaborators_tests.cpp)
    target_link_libraries(gpu_collaborators_tests PRIVATE tessera_gpu tessera_rhi_null)
    add_test(NAME gpu_collaborators COMMAND gpu_collaborators_tests)

    # The gradient record math and table (ADR-076): the shader-shaped ramp against the banded
    # sampler, the position of every kind, packing limits and the table's capacities.
    add_executable(gradient_math_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/gradient_math_tests.cpp)
    target_link_libraries(gradient_math_tests PRIVATE tessera_gpu)
    add_test(NAME gradient_math COMMAND gradient_math_tests)

    # ClipStateTable polygon pooling (ADR-068 slice 5, issue #673): the vertex pool, deduplication
    # and the over-limit fallback.
    add_executable(clip_state_polygon_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/clip_state_polygon_tests.cpp)
    target_link_libraries(clip_state_polygon_tests PRIVATE tessera_gpu tessera_rhi_null)
    add_test(NAME clip_state_polygon COMMAND clip_state_polygon_tests)
endif()
