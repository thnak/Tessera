# SPDX-License-Identifier: MIT

# Stage (ADR-126, docs/design/stage/): the retained 3D scene core (handles, SoA storage, transform
# sweep, culling, picking, dump), the element catalog and builder, frame expressions, tier selection
# and the Tier 0 CPU projection. CPU only: no RHI, no window, no 2D scene graph.
#
# The catalog is its own small library so the TSX lowering can validate element and prop names
# against the one table without linking the scene, the builder or the style engine.
add_library(tessera_stage_catalog STATIC
    catalog.cpp
    catalog_table.cpp
    tier.cpp)

target_include_directories(tessera_stage_catalog PUBLIC
    ${PROJECT_SOURCE_DIR}/include)
target_compile_features(tessera_stage_catalog PUBLIC cxx_std_23)
target_link_libraries(tessera_stage_catalog PUBLIC tessera_hal_caps)

add_library(tessera_stage STATIC
    builder.cpp
    builder_validate.cpp
    builder_frame.cpp
    frame.cpp
    math.cpp
    scene.cpp
    scene_dump.cpp
    scene_pick.cpp
    scene_update.cpp
    tier0_mesh.cpp
    tier0_raster.cpp)

target_include_directories(tessera_stage PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR})

target_include_directories(tessera_stage PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_stage PUBLIC cxx_std_23)

target_link_libraries(tessera_stage PUBLIC tessera_stage_catalog tessera_hal_caps tessera_style_color)
target_link_libraries(tessera_stage PRIVATE tessera_diagnostics)
