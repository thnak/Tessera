# SPDX-License-Identifier: MIT

add_library(tessera_path STATIC
    path_rasterizer.cpp
    path_scale.cpp
    path_texture_cache.cpp
    phase_texture_pool.cpp
    path_texture_key.cpp
    gpu_path_encoder.cpp
    gpu_path_arena.cpp
    gpu_path_document.cpp
    gpu_path_flatten.cpp
    gpu_path_rasterizer.cpp
    gpu_path_rasterizer_pack.cpp
    raster_route.cpp
    svg_document_cache.cpp
    svg_loader.cpp
    svg_texture.cpp)

target_include_directories(tessera_path PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_path PUBLIC cxx_std_23)

target_link_libraries(tessera_path PUBLIC tessera_rhi)

if (TESSERA_ENABLE_THORVG)
    target_sources(tessera_path PRIVATE
        svg_prescan.cpp
        thorvg_path_rasterizer.cpp
        thorvg_svg_loader.cpp)
    target_compile_definitions(tessera_path PRIVATE TESSERA_HAVE_THORVG=1)
    target_link_libraries(tessera_path PRIVATE tessera_thorvg)
endif()

# The Lottie decoder (ADR-154): its own archive, so only an application that shows a Lottie links it
# and ThorVG's Lottie loader.
add_library(tessera_lottie_decoder STATIC lottie_animation.cpp)
target_include_directories(tessera_lottie_decoder PUBLIC ${PROJECT_SOURCE_DIR}/include)
target_compile_features(tessera_lottie_decoder PUBLIC cxx_std_23)
if (TESSERA_ENABLE_THORVG)
    target_sources(tessera_lottie_decoder PRIVATE lottie_graph.cpp thorvg_lottie_loader.cpp)
    target_compile_definitions(tessera_lottie_decoder PRIVATE TESSERA_HAVE_THORVG=1)
    target_link_libraries(tessera_lottie_decoder PRIVATE tessera_thorvg_lottie)
endif()

# Layering gate (configure time): the third-party dependencies must not leak out of their
# adapters. Only these implementation files may include a ThorVG header; public headers, UI code,
# renderer code and the PoC tools go through the path seam. The check runs in every configuration,
# including the default one where ThorVG is disabled.
set(_path_adapter_names thorvg_path_rasterizer.cpp thorvg_svg_loader.cpp
    thorvg_lottie_loader.cpp)
set(_path_layering_violations "")
file(GLOB_RECURSE _path_scan_files
    "${PROJECT_SOURCE_DIR}/include/tessera/*.hpp"
    "${PROJECT_SOURCE_DIR}/src/*.cpp"
    "${PROJECT_SOURCE_DIR}/src/*.hpp"
    "${PROJECT_SOURCE_DIR}/tools/*.cpp"
    "${PROJECT_SOURCE_DIR}/tools/*.hpp")
foreach(_path_file IN LISTS _path_scan_files)
    get_filename_component(_path_file_name "${_path_file}" NAME)
    if (_path_file_name IN_LIST _path_adapter_names)
        continue()
    endif()
    file(READ "${_path_file}" _path_file_content)
    if (_path_file_content MATCHES "#[ \t]*include[ \t]*[<\"]thorvg[./]")
        list(APPEND _path_layering_violations "${_path_file}")
    endif()
endforeach()
if (_path_layering_violations)
    string(REPLACE ";" " or src/rendering/path/" _path_adapter_text
        "${_path_adapter_names}")
    string(REPLACE ";" "\n  " _path_violation_text "${_path_layering_violations}")
    message(FATAL_ERROR
        "ThorVG headers may only be included by src/rendering/path/${_path_adapter_text}; "
        "found in:\n  ${_path_violation_text}")
endif()

# Path-owned tests. They are registered from this subdirectory (sources still under tests/unit) so
# the path lane never edits the shared tests/unit registry while other lanes are working in it.
# The subdirectory is added before the root enable_testing() call, so enable it here; CTest still
# reads the top-level CTestTestfile. The GPU draw test lives in tests/gpu because it needs the
# batched2d renderer.
if (TESSERA_BUILD_TESTS)
    enable_testing()

    add_executable(path_texture_cache_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/path_texture_cache_tests.cpp)
    target_link_libraries(path_texture_cache_tests PRIVATE tessera_path)
    add_test(NAME path_texture_cache COMMAND path_texture_cache_tests)

    add_executable(path_texture_cache_retire_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/path_texture_cache_retire_tests.cpp)
    target_link_libraries(path_texture_cache_retire_tests PRIVATE tessera_path)
    add_test(NAME path_texture_cache_retire COMMAND path_texture_cache_retire_tests)

    add_executable(path_phase_reuse_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/path_phase_reuse_tests.cpp)
    target_link_libraries(path_phase_reuse_tests PRIVATE tessera_path)
    add_test(NAME path_phase_reuse COMMAND path_phase_reuse_tests)

    add_executable(path_renderer_seam_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/path_renderer_seam_tests.cpp)
    target_link_libraries(path_renderer_seam_tests PRIVATE tessera_path)
    add_test(NAME path_renderer_seam COMMAND path_renderer_seam_tests)

    add_executable(raster_route_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/raster_route_tests.cpp)
    target_link_libraries(raster_route_tests PRIVATE tessera_path)
    add_test(NAME raster_route COMMAND raster_route_tests)

    set(TESSERA_SVG_FIXTURE_DIR "${PROJECT_SOURCE_DIR}/tests/fixtures/svg")

    add_executable(gpu_path_encoder_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/gpu_path_encoder_tests.cpp)
    target_link_libraries(gpu_path_encoder_tests PRIVATE tessera_path)
    add_test(NAME gpu_path_encoder COMMAND gpu_path_encoder_tests)

    add_executable(path_dash_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/path_dash_tests.cpp)
    target_link_libraries(path_dash_tests PRIVATE tessera_path)
    add_test(NAME path_dash COMMAND path_dash_tests)

    add_executable(path_translucent_target_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/path_translucent_target_tests.cpp)
    target_link_libraries(path_translucent_target_tests PRIVATE tessera_path)
    add_test(NAME path_translucent_target COMMAND path_translucent_target_tests)

    add_executable(svg_loader_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/svg_loader_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/svg_loader_reject_checks.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/svg_loader_gradient_checks.cpp)
    target_link_libraries(svg_loader_tests PRIVATE tessera_path)
    target_compile_definitions(svg_loader_tests PRIVATE
        TESSERA_SVG_FIXTURE_DIR="${TESSERA_SVG_FIXTURE_DIR}")
    add_test(NAME svg_loader COMMAND svg_loader_tests)

    add_executable(svg_document_cache_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/svg_document_cache_tests.cpp)
    target_link_libraries(svg_document_cache_tests PRIVATE tessera_path)
    target_compile_definitions(svg_document_cache_tests PRIVATE
        TESSERA_SVG_FIXTURE_DIR="${TESSERA_SVG_FIXTURE_DIR}")
    add_test(NAME svg_document_cache COMMAND svg_document_cache_tests)
endif()
