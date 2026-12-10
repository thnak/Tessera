# SPDX-License-Identifier: MIT

# Stage (ADR-126, docs/design/stage/): the retained 3D scene core (handles, SoA storage, transform
# sweep, culling, picking, dump), the element catalog and builder, tier selection and the Tier 0 CPU
# projection. CPU only: no RHI, no window, no 2D scene graph.
add_library(tessera_stage STATIC
    catalog.cpp
    catalog_table.cpp
    builder.cpp
    builder_validate.cpp
    builder_frame.cpp
    frame.cpp
    math.cpp
    scene.cpp
    scene_dump.cpp
    scene_pick.cpp
    scene_update.cpp
    tier.cpp
    tier0_mesh.cpp
    tier0_raster.cpp)

target_include_directories(tessera_stage PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR})

target_include_directories(tessera_stage PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_stage PUBLIC cxx_std_23)

target_link_libraries(tessera_stage PUBLIC tessera_hal_caps tessera_style)
