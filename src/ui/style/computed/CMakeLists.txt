# SPDX-License-Identifier: MIT

# The computed style and its readers: the value-only result of the cascade, the registry's initial
# values it is a delta over, and the typed readers layout, paint and text use (layout digest, grid,
# text decoration). No registry, no cascade, no stylesheet: those are `properties` and above, which
# produce the value. Layout, paint and text link this area, not the cascade.
#
# Layering: an area includes only areas listed before it in scripts/check_style_layering.py (AREAS).

add_library(tessera_style_computed STATIC
    computed_style.cpp
    computed_style_text.cpp
    cascade_properties.cpp
    cascade_typed_readers.cpp
    cascade_aggregate.cpp
    cursor_value.cpp
    style_defaults.cpp
    layout_digest.cpp
    grid_style.cpp
    text_decoration.cpp)

target_include_directories(tessera_style_computed
    PUBLIC ${PROJECT_SOURCE_DIR}/include
    PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/style)
target_compile_features(tessera_style_computed PUBLIC cxx_std_23)
target_link_libraries(tessera_style_computed PUBLIC tessera_value tessera_style_layout tessera_scene)
