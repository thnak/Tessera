# SPDX-License-Identifier: MIT

# 3D viewer slices 1 + 4 (ADR-099, docs/design/viewer3d.md): cgltf parse -> gltf_validate ->
# CPU Model (slice 1, no RHI), plus the slice-4 uploader/draw recorder (links RHI types only,
# no backend). Images decode through the repository image path.
add_library(tessera_viewer3d STATIC
    gltf_flatten.cpp
    gltf_loader.cpp
    gltf_materials.cpp
    gltf_validate.cpp
    gltf_validate_nodes.cpp
    viewer_upload.cpp
    viewer_draw.cpp)

target_include_directories(tessera_viewer3d PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_viewer3d PUBLIC cxx_std_23)

target_link_libraries(tessera_viewer3d PUBLIC
    tessera_cgltf
    tessera_image
    tessera_rhi)

# Fuzz-lite determinism harness for the loader (brief: fixed-seed mutator, error-or-model only).
if (TESSERA_BUILD_TESTS)
    enable_testing()

    add_executable(viewer3d_loader_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/viewer3d_loader_tests.cpp
        ${PROJECT_SOURCE_DIR}/tests/unit/viewer3d_loader_cases.cpp)
    target_link_libraries(viewer3d_loader_tests PRIVATE tessera_viewer3d)
    add_test(NAME viewer3d_loader COMMAND viewer3d_loader_tests)

    # Structural renderer tests (slice 4): validation, capability gating, the UInt16
    # choice, material records and the recorded null-backend stream - no GPU.
    add_executable(viewer3d_renderer_tests
        ${PROJECT_SOURCE_DIR}/tests/unit/viewer3d_renderer_tests.cpp)
    target_include_directories(viewer3d_renderer_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/tests/unit)
    target_link_libraries(viewer3d_renderer_tests PRIVATE
        tessera_viewer3d tessera_rhi_null)
    add_test(NAME viewer3d_renderer COMMAND viewer3d_renderer_tests)
endif()
