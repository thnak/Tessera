# SPDX-License-Identifier: MIT

# Raster map engine (ADR-101, docs/design/map-component.md): Web-Mercator tile math, the tile source
# seam, bounded tile cache, async loader on the runtime completion queue, software compositor,
# markers and the MapView interaction model. No network, no bundled tiles, no GPU dependency.
add_library(tessera_map STATIC
    land_tiles.cpp
    map_raster.cpp
    map_view.cpp
    map_view_input.cpp
    map_viewport.cpp
    marker_layer.cpp
    procedural_tiles.cpp
    tile_cache.cpp
    tile_loader.cpp
    tile_math.cpp
    tile_source.cpp)

target_include_directories(tessera_map PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_map PUBLIC cxx_std_23)

target_link_libraries(tessera_map PUBLIC tessera_runtime)

# The scene side (texture upload, paint, input). A separate target so tessera_map keeps no scene or
# RHI dependency.
add_library(tessera_map_host STATIC map_surface_host.cpp)
target_include_directories(tessera_map_host PUBLIC ${PROJECT_SOURCE_DIR}/include)
target_compile_features(tessera_map_host PUBLIC cxx_std_23)
target_link_libraries(tessera_map_host PUBLIC tessera_map tessera_rhi tessera_scene)
