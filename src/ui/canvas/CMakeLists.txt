# SPDX-License-Identifier: MIT

# The Canvas seam (P18, docs/design/canvas-seam.md): a borrowed foreign drawing surface painted
# inside a node's own paint slot through paint::NodePaintHook, plus the frame-loop host that
# advances ticking surfaces and dirties only the ones that changed. Like tessera_chart_host it
# is its own target so the scene-free paint types stay scene-free: this one links the scene
# (Node, dirty) and the paint pass surface, nothing else - no RHI device, no foreign runtime.
add_library(tessera_canvas STATIC
    canvas_host.cpp
    canvas_host_input.cpp
    canvas_surface.cpp)

target_include_directories(tessera_canvas PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_canvas PUBLIC cxx_std_23)

target_link_libraries(tessera_canvas PUBLIC tessera_scene tessera_paint tessera_runtime)

if (TESSERA_BUILD_TESTS)
    enable_testing()
    # Canvas surface + host (P18): attach/detach lifetime, in-slot paint order and clipping,
    # opacity, the tick/dirty contract and hook removal. Recording sink, ManualClock, no GPU.
    add_executable(canvas_surface_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/canvas_surface_tests.cpp)
    target_include_directories(canvas_surface_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(canvas_surface_tests PRIVATE tessera_style_assign
        tessera_canvas tessera_paint tessera_rhi_null tessera_runtime)
    add_test(NAME canvas_surface COMMAND canvas_surface_tests)

    # Mode-(a) path painting through the seam (issue #1723), split out of canvas_surface_tests
    # at the source-size limit.
    add_executable(canvas_path_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/canvas_path_tests.cpp)
    target_include_directories(canvas_path_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(canvas_path_tests PRIVATE tessera_style_assign
        tessera_canvas tessera_paint tessera_rhi_null tessera_runtime)
    add_test(NAME canvas_path COMMAND canvas_path_tests)

    # Mode (b) (issue #1720): the library-owned texture composite behind CanvasSurface -
    # texture-wins precedence, resize feedback + stretch, device-loss via null, the #1112
    # paint-cache replay of the borrowed pointer, the tick/advance swap under a ManualClock,
    # and the supports_texture query. Null device textures + recording sink, no GPU.
    add_executable(canvas_texture_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/canvas_texture_tests.cpp)
    target_include_directories(canvas_texture_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(canvas_texture_tests PRIVATE tessera_style_assign
        tessera_canvas tessera_paint tessera_rhi_null tessera_runtime tessera_gpu)
    add_test(NAME canvas_texture COMMAND canvas_texture_tests)

    # Mode (b) cache/tick/lifetime half (issue #1720), split out at the source-size limit:
    # paint-cache replay of the borrowed pointer, tick swap, detach/death, supports query.
    add_executable(canvas_texture_cache_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/canvas_texture_cache_tests.cpp)
    target_include_directories(canvas_texture_cache_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(canvas_texture_cache_tests PRIVATE tessera_style_assign
        tessera_canvas tessera_paint tessera_rhi_null tessera_runtime tessera_gpu)
    add_test(NAME canvas_texture_cache COMMAND canvas_texture_cache_tests)

    # Pointer forwarding (issue #1704): down/move(up)/cancel node-local through the real
    # InputRouter, virtual-over-callback precedence, binding-cap degradation, detach/death
    # silence, and the freehand stroke end to end. Deterministic, no GPU.
    add_executable(canvas_pointer_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/canvas_pointer_tests.cpp)
    target_include_directories(canvas_pointer_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(canvas_pointer_tests PRIVATE tessera_style_assign
        tessera_canvas tessera_paint tessera_rhi_null tessera_runtime)
    add_test(NAME canvas_pointer COMMAND canvas_pointer_tests)
endif()
